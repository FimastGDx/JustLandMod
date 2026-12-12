#include "News.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/MusicDownloadManager.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/utils/web.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace geode::prelude;

// The news feed is rendered by the game's own NewsPopup. The mod only:
//  * downloads the GDPS feed and puts it into MusicDownloadManager's news
//    fields, which the original popup reads (and copies into its own pages);
//  * serves the feed's images into the game's news image folder, then asks
//    the open popup to redraw, the same way the game's downloader would;
//  * blocks RobTop's own feed download/parsing, so it can never replace ours.
// Everything else (layout, paging, scrolling, title fonts, color tags, the
// YouTube alert and the unread badge) stays the game's original code.
namespace {
    constexpr auto NEWS_URL = "https://gdps.justland.fun/getNews";

    // the id of the newest post the player has opened; the same value the
    // game keeps in GameManager::m_newsLastReadID
    constexpr auto NEWS_LAST_READ_KEY = "newsLastReadID";

    // the last successfully downloaded feed, so posts stay visible offline
    constexpr auto NEWS_CACHE_FILE = "news_feed.json";

    using Clock = std::chrono::steady_clock;

    struct FeedBlock {
        enum class Kind {
            Text,
            Image,
            Video,
        };
        Kind kind = Kind::Text;
        std::string text;
        std::string url;
    };

    struct FeedEntry {
        int id = 0;
        std::string title;
        std::string subtitle;
        std::vector<FeedBlock> blocks;
    };

    struct ImageSource {
        std::string url;
        // YouTube does not always have maxresdefault; used when the first
        // URL does not resolve
        std::string fallback;
    };

    enum class State {
        Idle,
        Loading,
        Ready,
        Failed,
    };

    State s_state = State::Idle;
    std::vector<FeedEntry> s_feed;
    std::map<std::string, ImageSource> s_imageSources;
    std::set<std::string> s_activeDownloads;
    geode::async::TaskHolder<web::WebResponse> s_feedRequest;
    Clock::time_point s_lastAttempt{};
    Clock::time_point s_lastSuccess{};
    bool s_cacheLoaded = false;

    void startFetch();

    bool inCooldown(Clock::time_point since, int seconds) {
        if (since == Clock::time_point{}) return false;
        return Clock::now() - since < std::chrono::seconds(seconds);
    }

    std::string stringField(matjson::Value obj, char const* key) {
        if (!obj.contains(key)) return "";
        return obj[key].asString().unwrapOr("");
    }

    int intField(matjson::Value obj, char const* key) {
        if (!obj.contains(key)) return 0;
        return static_cast<int>(obj[key].asDouble().unwrapOr(0.0));
    }

    std::string cleanText(std::string text) {
        text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
        return text;
    }

    void parseBlocks(matjson::Value const& item, FeedEntry& entry) {
        if (item.contains("blocks")) {
            auto blocksValue = item["blocks"];
            if (blocksValue.isArray()) {
                auto array = blocksValue.asArray();
                if (array.isErr()) return;
                for (auto const& blockValue : array.unwrap()) {
                    if (!blockValue.isObject()) continue;
                    FeedBlock block;
                    auto type = stringField(blockValue, "type");
                    std::string url = stringField(blockValue, "url");
                    if (url.empty()) url = stringField(blockValue, "image");
                    if (type == "image" && !url.empty()) {
                        block.kind = FeedBlock::Kind::Image;
                        block.url = std::move(url);
                    }
                    else if (type == "video" && !url.empty()) {
                        block.kind = FeedBlock::Kind::Video;
                        block.url = std::move(url);
                    }
                    else {
                        block.kind = FeedBlock::Kind::Text;
                        block.text = cleanText(stringField(blockValue, "text"));
                        if (block.text.empty()) continue;
                    }
                    entry.blocks.push_back(std::move(block));
                }
                if (!entry.blocks.empty()) return;
            }
        }

        // older feeds only have a plain body
        auto body = cleanText(stringField(item, "body"));
        if (!body.empty()) {
            FeedBlock block;
            block.kind = FeedBlock::Kind::Text;
            block.text = std::move(body);
            entry.blocks.push_back(std::move(block));
        }
    }

    // accepts either a bare array of entries or { "items": [ ... ] }
    bool parseFeed(std::string const& text, std::vector<FeedEntry>& out) {
        auto parsed = matjson::parse(text);
        if (parsed.isErr()) return false;
        auto json = parsed.unwrap();

        std::vector<matjson::Value> items;
        if (json.isArray()) {
            auto array = json.asArray();
            if (array.isErr()) return false;
            items = array.unwrap();
        }
        else if (json.isObject() && json.contains("items")) {
            auto field = json["items"];
            if (!field.isArray()) return false;
            auto array = field.asArray();
            if (array.isErr()) return false;
            items = array.unwrap();
        }
        else {
            return false;
        }

        out.clear();
        for (auto const& item : items) {
            if (!item.isObject()) continue;
            FeedEntry entry;
            entry.id = intField(item, "id");
            entry.title = stringField(item, "title");
            entry.subtitle = stringField(item, "subtitle");
            parseBlocks(item, entry);
            if (entry.title.empty() && entry.blocks.empty()) continue;
            out.push_back(std::move(entry));
        }
        return true;
    }

    // the YouTube video id of a watch/short/embed link
    std::string youTubeId(std::string const& url) {
        std::string id;
        if (auto pos = url.find("v="); pos != std::string::npos) {
            id = url.substr(pos + 2);
        }
        else if (auto pos = url.find("youtu.be/"); pos != std::string::npos) {
            id = url.substr(pos + 9);
        }
        else if (auto pos = url.find("/embed/"); pos != std::string::npos) {
            id = url.substr(pos + 7);
        }
        else if (auto pos = url.find("/shorts/"); pos != std::string::npos) {
            id = url.substr(pos + 8);
        }
        if (auto cut = id.find_first_of("?&#/"); cut != std::string::npos) {
            id.resize(cut);
        }
        // keep only the characters a video id is made of
        std::string clean;
        for (char c : id) {
            if (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_') clean += c;
        }
        return clean;
    }

    // file extension of a URL, restricted to what the game can decode; the
    // news images are saved with the key as their file name, so it needs one
    std::string urlExtension(std::string const& url) {
        auto clean = url.substr(0, url.find_first_of("?#"));
        auto slash = clean.find_last_of('/');
        auto dot = clean.find_last_of('.');
        if (dot != std::string::npos && (slash == std::string::npos || dot > slash) && dot + 1 < clean.size()) {
            std::string ext = clean.substr(dot + 1);
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            if (ext == "jpg" || ext == "jpeg" || ext == "png" || ext == "gif" || ext == "bmp" || ext == "webp") {
                return "." + ext;
            }
        }
        return ".png";
    }

    uint32_t urlHash(std::string const& url) {
        uint32_t hash = 2166136261u;
        for (unsigned char c : url) {
            hash ^= c;
            hash *= 16777619u;
        }
        return hash;
    }

    // the game keeps news images as plain files named after the block's image
    // key, so the key carries a hash of the URL too: a changed picture gets a
    // new file instead of a stale cached texture
    std::string imageKeyFor(int newsId, std::string const& url, std::string const& extension = "") {
        auto ext = extension.empty() ? urlExtension(url) : extension;
        return fmt::format("jl_{}_{:08x}{}", newsId, urlHash(url), ext);
    }

    uint32_t be32(ByteSpan data, size_t offset) {
        return (uint32_t(data[offset]) << 24) | (uint32_t(data[offset + 1]) << 16) |
               (uint32_t(data[offset + 2]) << 8) | uint32_t(data[offset + 3]);
    }

    uint32_t le32(ByteSpan data, size_t offset) {
        return uint32_t(data[offset]) | (uint32_t(data[offset + 1]) << 8) |
               (uint32_t(data[offset + 2]) << 16) | (uint32_t(data[offset + 3]) << 24);
    }

    uint32_t le16(ByteSpan data, size_t offset) {
        return uint32_t(data[offset]) | (uint32_t(data[offset + 1]) << 8);
    }

    uint32_t be16(ByteSpan data, size_t offset) {
        return (uint32_t(data[offset]) << 8) | uint32_t(data[offset + 1]);
    }

    // the image's real pixel size, read from its header; the original popup
    // uses the block's width/height to keep the aspect ratio
    bool imageDimensions(ByteSpan data, int& width, int& height) {
        auto n = data.size();
        if (n >= 24 && data[0] == 0x89 && data[1] == 'P' && data[2] == 'N' && data[3] == 'G') {
            width = static_cast<int>(be32(data, 16));
            height = static_cast<int>(be32(data, 20));
            return width > 0 && height > 0;
        }
        if (n >= 10 && std::memcmp(data.data(), "GIF8", 4) == 0) {
            width = static_cast<int>(le16(data, 6));
            height = static_cast<int>(le16(data, 8));
            return width > 0 && height > 0;
        }
        if (n >= 26 && data[0] == 'B' && data[1] == 'M') {
            width = static_cast<int>(le32(data, 18));
            int rawHeight = static_cast<int>(le32(data, 22));
            height = rawHeight < 0 ? -rawHeight : rawHeight;
            return width > 0 && height > 0;
        }
        if (n >= 4 && data[0] == 0xFF && data[1] == 0xD8) {
            size_t i = 2;
            while (i + 4 <= n) {
                if (data[i] != 0xFF) {
                    ++i;
                    continue;
                }
                auto marker = data[i + 1];
                if (marker == 0xD8 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) {
                    i += 2;
                    continue;
                }
                auto length = be16(data, i + 2);
                if (length < 2) break;
                if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
                    if (i + 9 > n) break;
                    height = static_cast<int>(be16(data, i + 5));
                    width = static_cast<int>(be16(data, i + 7));
                    return width > 0 && height > 0;
                }
                i += 2 + length;
            }
            return false;
        }
        if (n >= 30 && std::memcmp(data.data(), "RIFF", 4) == 0 && std::memcmp(data.data() + 8, "WEBP", 4) == 0 &&
            std::memcmp(data.data() + 12, "VP8X", 4) == 0) {
            width = 1 + static_cast<int>(data[24] | (data[25] << 8) | (data[26] << 16));
            height = 1 + static_cast<int>(data[27] | (data[28] << 8) | (data[29] << 16));
            return width > 0 && height > 0;
        }
        return false;
    }

    bool cachedImageDimensions(std::string const& key, int& width, int& height) {
        auto mgr = MusicDownloadManager::sharedState();
        if (!mgr) return false;
        auto path = mgr->pathForNewsImage(key);
        auto data = file::readBinary(path.c_str());
        if (data.isErr()) return false;
        return imageDimensions(data.unwrap(), width, height);
    }

    NewsPopup* findOpenNewsPopup() {
        auto scene = CCDirector::sharedDirector()->getRunningScene();
        if (!scene) return nullptr;
        return findFirstChildRecursive<NewsPopup>(scene, [](NewsPopup*) { return true; });
    }

    void setPopupStatus(NewsPopup* popup, char const* text) {
        if (!popup || !popup->m_statusLabel) return;
        popup->m_statusLabel->setString(text);
    }

    void refreshMenuBadge() {
        auto scene = CCDirector::sharedDirector()->getRunningScene();
        if (!scene) return;
        if (auto menu = findFirstChildRecursive<MenuLayer>(scene, [](MenuLayer*) { return true; })) {
            // the game's own MenuLayer::updateNewsBadge, reading
            // MusicDownloadManager::hasUnreadNews()
            menu->updateNewsBadge();
        }
    }

    int latestNewsId() {
        int latest = 0;
        for (auto const& entry : s_feed) latest = std::max(latest, entry.id);
        return latest;
    }

    // fills the manager's news fields; the original NewsPopup copies them into
    // its pages and MusicDownloadManager::hasUnreadNews() drives the badge
    void populateManager() {
        auto mgr = MusicDownloadManager::sharedState();
        if (!mgr) return;

        std::vector<NewsItem> items;
        s_imageSources.clear();

        for (auto const& entry : s_feed) {
            NewsItem item{};
            item.m_id = entry.id;
            item.m_title = entry.title;
            item.m_subtitle = entry.subtitle;

            for (auto const& source : entry.blocks) {
                NewsBlock block{};
                if (source.kind == FeedBlock::Kind::Text) {
                    block.m_type = 0;
                    block.m_text = source.text;
                }
                else if (source.kind == FeedBlock::Kind::Image) {
                    auto key = imageKeyFor(entry.id, source.url);
                    block.m_type = 1;
                    block.m_imageKey = key;
                    block.m_isVideo = false;
                    // 16:9 until the picture is on disk; the real size is read
                    // from the downloaded file and the page redraws with it
                    block.m_imageWidth = 16;
                    block.m_imageHeight = 9;
                    int width = 0, height = 0;
                    if (cachedImageDimensions(key, width, height)) {
                        block.m_imageWidth = width;
                        block.m_imageHeight = height;
                    }
                    s_imageSources[key] = ImageSource{source.url, ""};
                }
                else {
                    auto videoId = youTubeId(source.url);
                    if (videoId.empty()) continue;
                    auto primary = fmt::format("https://img.youtube.com/vi/{}/maxresdefault.jpg", videoId);
                    auto fallback = fmt::format("https://img.youtube.com/vi/{}/mqdefault.jpg", videoId);
                    auto key = imageKeyFor(entry.id, primary, ".jpg");
                    block.m_type = 1;
                    block.m_imageKey = key;
                    block.m_imageWidth = 16;
                    block.m_imageHeight = 9;
                    block.m_isVideo = true;
                    // the original popup opens this URL after its own
                    // "Watch this video on YouTube?" alert
                    block.m_url = source.url;
                    s_imageSources[key] = ImageSource{primary, fallback};
                }
                item.m_blocks.push_back(std::move(block));
            }

            if (item.m_title.empty() && item.m_blocks.empty()) continue;
            items.push_back(std::move(item));
        }

        mgr->m_newsItems = std::move(items);
        mgr->m_newsFeedVersion = latestNewsId();
        mgr->m_latestNewsID = latestNewsId();
        mgr->m_triedToLoadNewsFeed = true;
    }

    void persistLastRead() {
        auto gameManager = GameManager::sharedState();
        if (!gameManager) return;
        Mod::get()->setSavedValue<int>(NEWS_LAST_READ_KEY, gameManager->m_newsLastReadID);
    }

    // the game keeps the read marker in GameManager, but the mod owns the feed,
    // so the mod's persistent copy is the source of truth across launches
    void applyLastRead() {
        auto gameManager = GameManager::sharedState();
        if (!gameManager) return;
        gameManager->m_newsLastReadID = Mod::get()->getSavedValue<int>(NEWS_LAST_READ_KEY, 0);
    }

    void saveCachedFeed(std::string const& body) {
        if (body.empty()) return;
        auto dir = Mod::get()->getSaveDir();
        if (auto err = file::createDirectoryAll(dir).err()) {
            log::warn("news: could not create the save folder: {}", *err);
        }
        auto path = dir / NEWS_CACHE_FILE;
        if (auto err = file::writeStringSafe(path, body).err()) {
            log::warn("news: could not cache the feed: {}", *err);
        }
    }

    void loadCachedFeed() {
        if (s_cacheLoaded) return;
        s_cacheLoaded = true;

        auto path = Mod::get()->getSaveDir() / NEWS_CACHE_FILE;
        auto text = file::readString(path);
        if (text.isErr()) return;

        std::vector<FeedEntry> entries;
        if (!parseFeed(text.unwrap(), entries)) return;

        s_feed = std::move(entries);
        s_state = State::Ready;
        populateManager();
    }

    // writes the picture where the game looks for news images, then lets the
    // original popup redraw the page that shows it
    void finishImageDownload(std::string const& key, ByteVector const& bytes, int width, int height) {
        auto mgr = MusicDownloadManager::sharedState();
        if (!mgr) return;

        // the game's news folder is created by its own image downloader, which
        // this hook replaces, so it has to be made here
        auto folder = mgr->pathForNewsFolder();
        if (auto err = file::createDirectoryAll(folder.c_str()).err()) {
            log::warn("news: could not create the news folder: {}", *err);
        }
        auto path = mgr->pathForNewsImage(key);
        if (auto err = file::writeBinarySafe(path.c_str(), bytes).err()) {
            log::warn("news: could not save image {}: {}", key, *err);
            s_activeDownloads.erase(key);
            if (auto popup = findOpenNewsPopup()) popup->newsImageFailed(key);
            return;
        }

        auto apply = [&](std::vector<NewsItem>& items) {
            for (auto& item : items) {
                for (auto& block : item.m_blocks) {
                    if (!block.m_isVideo && block.m_imageKey == key) {
                        block.m_imageWidth = width;
                        block.m_imageHeight = height;
                    }
                }
            }
        };
        apply(mgr->m_newsItems);
        if (auto popup = findOpenNewsPopup()) {
            apply(popup->m_items);
        }

        s_activeDownloads.erase(key);
        if (auto popup = findOpenNewsPopup()) popup->newsImageDownloaded(key);
    }

    void requestImage(std::string const& key, std::string const& url, std::string const& fallback) {
        geode::async::spawn(
            web::WebRequest().get(url),
            [key, url, fallback](web::WebResponse response) mutable {
                auto retryFallback = [&]() {
                    if (!fallback.empty()) {
                        requestImage(key, fallback, "");
                    }
                    else {
                        s_activeDownloads.erase(key);
                        if (auto popup = findOpenNewsPopup()) popup->newsImageFailed(key);
                    }
                };
                if (!response.ok()) {
                    log::warn("news: image {} failed ({})", url, response.code());
                    retryFallback();
                    return;
                }
                auto bytes = std::move(response).data();
                if (bytes.empty()) {
                    retryFallback();
                    return;
                }
                // the popup needs the real size to lay the picture out, so a
                // file it cannot decode is treated as a failed download
                int width = 0, height = 0;
                if (!imageDimensions(bytes, width, height)) {
                    log::warn("news: image {} is not a picture", url);
                    retryFallback();
                    return;
                }
                // YouTube answers missing maxresdefault with a 120x90 grey
                // placeholder instead of an error; mqdefault is the fallback
                if (!fallback.empty() && width <= 120) {
                    log::warn("news: image {} has no large version", url);
                    retryFallback();
                    return;
                }
                finishImageDownload(key, bytes, width, height);
            }
        );
    }

    void startFetch() {
        if (s_state == State::Loading) return;
        s_state = State::Loading;
        s_lastAttempt = Clock::now();

        s_feedRequest.spawn(
            "JustLand news",
            web::WebRequest().get(NEWS_URL),
            [](web::WebResponse response) {
                std::vector<FeedEntry> entries;
                std::string body;
                bool ok = false;
                if (response.ok()) {
                    body = response.string().unwrapOr("");
                    ok = parseFeed(body, entries);
                }

                if (!ok) {
                    log::warn("news: feed request failed ({})", response.code());
                    // keep showing the cached posts if there are any
                    s_state = s_feed.empty() ? State::Failed : State::Ready;
                    if (auto popup = findOpenNewsPopup(); popup && popup->m_items.empty()) {
                        setPopupStatus(popup, "Could not load news.");
                    }
                    return;
                }

                s_feed = std::move(entries);
                s_state = State::Ready;
                s_lastSuccess = Clock::now();
                saveCachedFeed(body);
                populateManager();

                if (auto popup = findOpenNewsPopup()) {
                    // copies the fresh posts into the popup (marking the feed
                    // read, like the original) and redraws the current page
                    popup->refreshFromManager();
                    persistLastRead();
                }
                refreshMenuBadge();
            }
        );
    }
}

namespace News {
    void refresh() {
        applyLastRead();
        loadCachedFeed();

        if (s_state == State::Loading) return;
        // a good feed is refreshed once a minute; after a failure, wait a bit
        // longer before asking the server again
        auto lastGood = s_lastSuccess != Clock::time_point{} && s_lastAttempt <= s_lastSuccess;
        if (lastGood && inCooldown(s_lastSuccess, 60)) return;
        if (!lastGood && s_lastAttempt > s_lastSuccess && inCooldown(s_lastAttempt, 30)) return;
        startFetch();
    }

    void onOpened() {
        // the popup's init copied the manager's posts and the original
        // refreshFromManager() already advanced the read marker
        persistLastRead();
    }

    void onTryUpdateNewsFeed() {
        switch (s_state) {
            case State::Loading:
                return;
            case State::Ready: {
                // the feed is in the manager already; the only thing left is
                // to tell the player when the server has no posts at all
                auto popup = findOpenNewsPopup();
                if (!popup || !popup->m_items.empty()) return;
                auto mgr = MusicDownloadManager::sharedState();
                if (mgr && mgr->m_newsItems.empty()) {
                    setPopupStatus(popup, "No news yet.");
                }
                return;
            }
            case State::Failed: {
                // reopening News retries, but not on every redraw; while the
                // retry runs the popup keeps the game's "Loading news..."
                if (!inCooldown(s_lastAttempt, 5)) {
                    startFetch();
                }
                else if (auto popup = findOpenNewsPopup(); popup && popup->m_items.empty()) {
                    setPopupStatus(popup, "Could not load news.");
                }
                return;
            }
            case State::Idle:
                startFetch();
                return;
        }
    }

    void onDownloadNewsImage(std::string const& imageKey) {
        auto source = s_imageSources.find(imageKey);
        if (source == s_imageSources.end()) return;
        if (!s_activeDownloads.insert(imageKey).second) return;
        requestImage(imageKey, source->second.url, source->second.fallback);
    }
}

// The GDPS feed replaces the game's own news feed completely.
class $modify(JLNewsMusicDownloadManager, MusicDownloadManager) {
    // the original would check RobTop's news_version.txt and download the
    // vanilla feed; the mod's own request takes its place
    void tryUpdateNewsFeed() {
        News::onTryUpdateNewsFeed();
    }

    // never parse RobTop's cached/downloaded feed over the GDPS posts
    void parseNewsFeed() {}

    void downloadNewsFeed() {}

    // the original downloads from RobTop's custom content URL; the mod serves
    // the feed's own image URLs instead
    void downloadNewsImage(std::string imageKey) {
        News::onDownloadNewsImage(imageKey);
    }
};
