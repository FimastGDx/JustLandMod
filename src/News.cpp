#include "News.hpp"

#include "EmbeddedImage.hpp"
#include "IntroAssets.hpp"

#include <Geode/Geode.hpp>
#include <Geode/ui/Label.hpp>
#include <Geode/ui/MDTextArea.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/web.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <utility>
#include <vector>

using namespace geode::prelude;

namespace {
    constexpr auto NEWS_URL = "https://gdps.justland.fun/getNews";

    // the id of the newest news item the player has already opened;
    // same name as the game's own field so it means the same thing
    constexpr auto NEWS_LAST_READ_KEY = "newsLastReadID";

    struct NewsBlock {
        enum class Type {
            Text,
            Image,
            Video,
        };
        Type type = Type::Text;
        std::string text;
        std::string url;
        std::string image;
    };

    struct NewsEntry {
        int id = 0;
        std::string title;
        std::string subtitle;
        std::vector<NewsBlock> blocks;
    };

    enum class FetchState {
        Idle,
        Loading,
        Ready,
        Failed,
    };

    geode::async::TaskHolder<web::WebResponse> s_requests;
    std::vector<NewsEntry> s_entries;
    FetchState s_state = FetchState::Idle;

    class NewsPopupLayer;
    NewsPopupLayer* s_popup = nullptr;

    // decoded images, kept for the session so paging back and forth is instant
    std::map<std::string, Ref<CCTexture2D>> s_textures;

    void startFetch();

    int lastReadNewsId() {
        return Mod::get()->getSavedValue<int>(NEWS_LAST_READ_KEY, 0);
    }

    // newest item in the feed; also the feed's version, like MusicDownloadManager's feed version
    int latestNewsId() {
        int latest = 0;
        for (auto const& entry : s_entries) latest = std::max(latest, entry.id);
        return latest;
    }

    void refreshMenuBadge() {
        auto scene = CCDirector::sharedDirector()->getRunningScene();
        if (!scene) return;
        if (auto menu = findFirstChildRecursive<MenuLayer>(scene, [](MenuLayer*) { return true; })) {
            // hooks the game's own MenuLayer::updateNewsBadge
            menu->updateNewsBadge();
        }
    }

    std::string stringField(matjson::Value obj, char const* key) {
        if (!obj.contains(key)) return "";
        return obj[key].asString().unwrapOr("");
    }

    int intField(matjson::Value obj, char const* key) {
        if (!obj.contains(key)) return 0;
        return static_cast<int>(obj[key].asDouble().unwrapOr(0.0));
    }

    void parseBlocks(matjson::Value const& item, NewsEntry& entry) {
        if (item.contains("blocks")) {
            auto blocksValue = item["blocks"];
            if (blocksValue.isArray()) {
                auto array = blocksValue.asArray();
                if (array.isErr()) return;
                for (auto const& blockValue : array.unwrap()) {
                    if (!blockValue.isObject()) continue;
                    NewsBlock block;
                    auto type = stringField(blockValue, "type");
                    if (type == "image") block.type = NewsBlock::Type::Image;
                    else if (type == "video") block.type = NewsBlock::Type::Video;
                    else block.type = NewsBlock::Type::Text;
                    block.text = stringField(blockValue, "text");
                    block.url = stringField(blockValue, "url");
                    block.image = stringField(blockValue, "image");
                    if (block.type == NewsBlock::Type::Text && block.text.empty()) continue;
                    if (block.type != NewsBlock::Type::Text && block.url.empty() && block.image.empty()) continue;
                    entry.blocks.push_back(std::move(block));
                }
                if (!entry.blocks.empty()) return;
            }
        }

        // older feeds only have a plain body
        auto body = stringField(item, "body");
        if (!body.empty()) {
            NewsBlock block;
            block.type = NewsBlock::Type::Text;
            block.text = body;
            entry.blocks.push_back(std::move(block));
        }
    }

    // accepts either a bare array of entries or { "items": [ ... ] }
    bool parseEntries(std::string const& text, std::vector<NewsEntry>& out) {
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
            NewsEntry entry;
            entry.id = intField(item, "id");
            entry.title = stringField(item, "title");
            entry.subtitle = stringField(item, "subtitle");
            parseBlocks(item, entry);
            if (entry.title.empty() && entry.blocks.empty()) continue;
            out.push_back(std::move(entry));
        }
        return true;
    }

    // the preview image of a YouTube link
    std::string youTubeThumbnail(std::string const& url) {
        std::string id;
        if (auto pos = url.find("v="); pos != std::string::npos) {
            id = url.substr(pos + 2);
            if (auto amp = id.find('&'); amp != std::string::npos) id.resize(amp);
        }
        else if (auto pos = url.find("youtu.be/"); pos != std::string::npos) {
            id = url.substr(pos + 9);
            if (auto cut = id.find_first_of("?&#"); cut != std::string::npos) id.resize(cut);
        }
        if (id.empty()) return "";
        return fmt::format("https://img.youtube.com/vi/{}/hqdefault.jpg", id);
    }

    CCTexture2D* textureFromBytes(geode::ByteVector const& bytes) {
        if (bytes.empty()) return nullptr;
        auto image = new CCImage();
        image->autorelease();
        if (!image->initWithImageData(const_cast<unsigned char*>(bytes.data()), static_cast<int>(bytes.size()))) {
            return nullptr;
        }
        auto texture = new CCTexture2D();
        texture->autorelease();
        if (!texture->initWithImage(image)) return nullptr;
        return texture;
    }

    using TextureCallback = geode::Function<void(CCTexture2D*)>;

    void requestTexture(std::string const& url, TextureCallback onReady) {
        if (url.empty()) {
            onReady(nullptr);
            return;
        }
        // a cache hit answers right away, so reopening the popup shows the media instantly
        if (auto known = s_textures.find(url); known != s_textures.end()) {
            onReady(known->second);
            return;
        }

        geode::async::spawn(
            web::WebRequest().get(url),
            [url, onReady = std::move(onReady)](web::WebResponse response) mutable {
                CCTexture2D* texture = nullptr;
                if (response.ok()) texture = textureFromBytes(response.data());
                if (texture) s_textures.emplace(url, texture);
                onReady(texture);
            }
        );
    }

    // the page arrows; the game's own arrow frame when it exists
    CCNode* arrowSprite(bool flipped) {
        CCNode* node = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        if (!node) node = makeEmbeddedSprite(NEWS_ARROW_PNG, sizeof(NEWS_ARROW_PNG));
        if (!node) return ButtonSprite::create(flipped ? "<" : ">", "bigFont.fnt", "GJ_button_01.png", 0.7f);
        if (auto sprite = typeinfo_cast<CCSprite*>(node)) sprite->setFlipX(flipped);
        return node;
    }

    // the YouTube overlay the game itself uses on news video previews
    CCNode* playBadgeSprite() {
        if (auto frame = CCSprite::createWithSpriteFrameName("youtubePlayButton_001.png")) return frame;
        return makeEmbeddedSprite(NEWS_PLAY_PNG, sizeof(NEWS_PLAY_PNG));
    }

    // the markdown parser treats a single newline as a soft break (a space):
    // turn one "\n" into a hard break and a blank line into a paragraph break
    std::string normalizeLines(std::string const& text) {
        std::string out;
        out.reserve(text.size() + 16);
        size_t i = 0;
        while (i < text.size()) {
            char c = text[i];
            if (c == '\r') {
                i++;
                continue;
            }
            if (c != '\n') {
                out += c;
                i++;
                continue;
            }
            size_t run = 0;
            while (i < text.size() && (text[i] == '\n' || text[i] == '\r')) {
                if (text[i] == '\n') run++;
                i++;
            }
            out += run > 1 ? "\n\n" : "  \n";
        }
        return out;
    }

    // RobTop's chat font in a small text area; the markdown renderer understands
    // the game's color tags (<cg>, <cr>, ...) and wraps words for us
    geode::MDTextArea* createBodyText(std::string const& text, float width) {
        geode::MDConfig config;
        if (auto font = geode::BitmapFont::load("chatFont.fnt")) {
            config.setFontRegular(font);
            config.setFontBold(font);
            config.setFontItalic(font);
            config.setFontBoldItalic(font);
            config.setFontMono(font);
        }
        config.setFontScale(0.9f);
        config.setParagraphSpacing(4.f);
        return geode::MDTextArea::create(normalizeLines(text), width, config);
    }

    class NewsPopupLayer : public Popup {
    public:
        static NewsPopupLayer* create() {
            auto winSize = CCDirector::sharedDirector()->getWinSize();
            // a big but still screen-friendly popup on every aspect ratio
            float width = std::min(winSize.width * 0.80f, 420.f);
            float height = std::min(winSize.height * 0.78f, 270.f);

            auto ret = new NewsPopupLayer();
            if (ret->init(width, height)) {
                ret->autorelease();
                return ret;
            }
            delete ret;
            return nullptr;
        }

        bool init(float width, float height) {
            // Popup draws the normal brown GD popup background and the close button
            if (!Popup::init(width, height)) return false;

            m_popupW = width;
            m_popupH = height;
            setTitle("News", "goldFont.fnt", 0.8f, 16.f);

            // Popup keeps m_mainLayer centered on the screen with its own size,
            // so its children are positioned from the popup's bottom-left corner.
            // The page arrows own the bottom strip, the title owns the top one.
            m_scrollW = m_popupW - 36.f;
            m_scrollH = m_popupH - 78.f;
            m_scroll = ScrollLayer::create(CCSize(m_scrollW, m_scrollH));
            m_scroll->setPosition(ccp(m_popupW / 2.f, 40.f + m_scrollH / 2.f));
            m_mainLayer->addChild(m_scroll, 3);

            // page counter between the arrows at the bottom, like RobTop's news
            m_pageLabel = CCLabelBMFont::create("", "bigFont.fnt");
            m_pageLabel->setScale(0.5f);
            m_pageLabel->setAnchorPoint(ccp(0.5f, 0.5f));
            m_pageLabel->setPosition(ccp(m_popupW / 2.f, 20.f));
            m_mainLayer->addChild(m_pageLabel, 2);

            // page arrows in the bottom corners of the popup, like RobTop's news
            m_prev = CCMenuItemSpriteExtra::create(arrowSprite(true), this, menu_selector(NewsPopupLayer::onPrev));
            m_prev->setPosition(ccp(30.f, 20.f));
            m_prev->setScale(0.7f);
            m_next = CCMenuItemSpriteExtra::create(arrowSprite(false), this, menu_selector(NewsPopupLayer::onNext));
            m_next->setPosition(ccp(m_popupW - 30.f, 20.f));
            m_next->setScale(0.7f);
            m_navMenu = CCMenu::create();
            m_navMenu->addChild(m_prev);
            m_navMenu->addChild(m_next);
            m_mainLayer->addChild(m_navMenu, 2);

            rebuild();
            return true;
        }

        void onClose(CCObject* sender) override {
            m_closed = true;
            if (s_popup == this) s_popup = nullptr;
            Popup::onClose(sender);
        }

        void onPrev(CCObject*) {
            if (m_index > 0) {
                m_index--;
                rebuild();
            }
        }

        void onNext(CCObject*) {
            if (static_cast<size_t>(m_index + 1) < s_entries.size()) {
                m_index++;
                rebuild();
            }
        }

        void onRetry(CCObject*) {
            if (s_state == FetchState::Loading) return;
            s_state = FetchState::Idle;
            startFetch();
            rebuild();
        }

        void onMediaClick(CCObject*) {
            if (!m_mediaUrl.empty()) geode::utils::web::openLinkInBrowser(m_mediaUrl);
        }

        // redraws the post area for the current fetch state and page
        void rebuild() {
            if (!m_scroll) return;

            m_token++;
            m_mediaUrl.clear();
            m_mediaHolder = nullptr;
            m_mediaTop = 0.f;
            m_mediaHeight = 0.f;
            m_layoutHeight = 0.f;
            m_placements.clear();
            m_scroll->m_contentLayer->removeAllChildrenWithCleanup(true);

            m_index = std::clamp(m_index, 0, std::max(0, static_cast<int>(s_entries.size()) - 1));

            if (m_pageLabel) m_pageLabel->setVisible(false);
            if (m_navMenu) m_navMenu->setVisible(false);

            if (s_state == FetchState::Idle || s_state == FetchState::Loading) {
                showStatus("Loading news...", false);
                return;
            }
            if (s_state == FetchState::Failed) {
                showStatus("Could not load news.", true);
                return;
            }
            if (s_entries.empty()) {
                showStatus("No news yet.", false);
                return;
            }

            buildEntry(s_entries[m_index]);

            if (m_pageLabel) {
                m_pageLabel->setString(fmt::format("{} of {}", m_index + 1, s_entries.size()).c_str());
                m_pageLabel->setVisible(true);
            }
            if (m_navMenu) {
                m_navMenu->setVisible(true);
                bool hasPrev = m_index > 0;
                bool hasNext = static_cast<size_t>(m_index + 1) < s_entries.size();
                m_prev->setEnabled(hasPrev);
                m_next->setEnabled(hasNext);
                m_prev->setOpacity(hasPrev ? 255 : 110);
                m_next->setOpacity(hasNext ? 255 : 110);
            }

            // the page is on screen: the news is read
            int latest = latestNewsId();
            if (latest > lastReadNewsId()) {
                Mod::get()->setSavedValue<int>(NEWS_LAST_READ_KEY, latest);
                refreshMenuBadge();
            }
        }

    private:
        struct Placement {
            CCNode* node;
            float x;
            float top;
        };

        void showStatus(std::string const& text, bool retry) {
            auto layer = m_scroll->m_contentLayer;
            layer->setContentSize({ m_scrollW, m_scrollH });

            auto label = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
            label->setScale(0.55f);
            label->setPosition(ccp(m_scrollW / 2.f, m_scrollH / 2.f + (retry ? 24.f : 0.f)));
            layer->addChild(label, 1);

            if (retry) {
                auto sprite = ButtonSprite::create("Retry", "bigFont.fnt", "GJ_button_01.png", 0.8f);
                auto button = CCMenuItemSpriteExtra::create(sprite, this, menu_selector(NewsPopupLayer::onRetry));
                auto menu = CCMenu::create();
                menu->addChild(button);
                menu->setPosition(ccp(m_scrollW / 2.f, m_scrollH / 2.f - 26.f));
                layer->addChild(menu, 1);
            }

            m_scroll->scrollToTop();
        }

        // centered title and subtitle, the text blocks in the game's chat font,
        // then one image or video preview; everything scrolls inside m_scroll
        void buildEntry(NewsEntry const& entry) {
            float W = m_scrollW;
            float pad = 10.f;
            float contentW = W - pad * 2.f;
            float y = 6.f;

            if (!entry.subtitle.empty()) {
                auto label = CCLabelBMFont::create(entry.subtitle.c_str(), "bigFont.fnt");
                label->setScale(0.45f);
                label->setAlignment(kCCTextAlignmentCenter);
                label->setAnchorPoint(ccp(0.5f, 1.f));
                label->setWidth(contentW / 0.45f);
                m_scroll->m_contentLayer->addChild(label, 1);
                m_placements.push_back({ label, W / 2.f, y });
                y += label->getContentSize().height * 0.45f + 3.f;
            }

            if (!entry.title.empty()) {
                auto label = CCLabelBMFont::create(entry.title.c_str(), "bigFont.fnt");
                label->setScale(0.65f);
                label->setAlignment(kCCTextAlignmentCenter);
                label->setAnchorPoint(ccp(0.5f, 1.f));
                label->setWidth(contentW / 0.65f);
                m_scroll->m_contentLayer->addChild(label, 1);
                m_placements.push_back({ label, W / 2.f, y });
                y += label->getContentSize().height * 0.65f + 8.f;
            }

            for (auto const& block : entry.blocks) {
                if (block.type != NewsBlock::Type::Text) continue;
                auto text = createBodyText(block.text, contentW);
                if (!text) continue;
                text->setAnchorPoint(ccp(0.5f, 1.f));
                m_scroll->m_contentLayer->addChild(text, 1);
                m_placements.push_back({ text, W / 2.f, y });
                y += text->getContentSize().height + 5.f;
            }

            for (auto const& block : entry.blocks) {
                if (block.type == NewsBlock::Type::Text) continue;
                y += 4.f;
                m_mediaTop = y;
                // a video preview is shown at the usual 16:9 shape; an image takes
                // a placeholder slot until its real aspect ratio is known
                m_mediaHeight = block.type == NewsBlock::Type::Video ? contentW * 9.f / 16.f : contentW * 0.5f;
                m_mediaHolder = CCNode::create();
                // the holder's box must match the media slot so the content layer's
                // culling keeps it visible while only part of it is on screen
                m_mediaHolder->setAnchorPoint(ccp(0.5f, 1.f));
                m_mediaHolder->setContentSize(CCSize(contentW, m_mediaHeight));
                m_scroll->m_contentLayer->addChild(m_mediaHolder, 1);
                m_placements.push_back({ m_mediaHolder, W / 2.f, y });
                y += m_mediaHeight;
                m_mediaBlock = block;

                auto waiting = CCLabelBMFont::create("Loading image...", "bigFont.fnt");
                waiting->setScale(0.4f);
                waiting->setColor(ccc3(190, 190, 190));
                waiting->setPosition(ccp(contentW / 2.f, m_mediaHeight / 2.f));
                m_mediaHolder->addChild(waiting);
                break;
            }

            m_layoutHeight = y + (m_mediaHolder ? 10.f : 6.f);

            applyLayout();
            m_scroll->scrollToTop();

            if (m_mediaHolder) loadMedia();
        }

        void applyLayout() {
            auto layer = m_scroll->m_contentLayer;
            float H = std::max(m_layoutHeight, m_scrollH);
            layer->setContentSize({ m_scrollW, H });
            for (auto const& placement : m_placements) {
                placement.node->setPosition(ccp(placement.x, H - placement.top));
            }
        }

        // keeps the scroll position while the media slot changes height
        void relayout() {
            float offset = m_scroll->getScrollFromTop();
            m_layoutHeight = m_mediaTop + m_mediaHeight + 10.f;
            if (m_mediaHolder) {
                m_mediaHolder->setContentSize(CCSize(m_scrollW - 20.f, m_mediaHeight));
            }
            applyLayout();
            m_scroll->scrollToFromTop(offset);
        }

        void loadMedia() {
            auto block = m_mediaBlock;
            std::string imageUrl = block.image;
            if (block.type == NewsBlock::Type::Video) {
                auto thumbnail = youTubeThumbnail(block.url);
                if (!thumbnail.empty()) imageUrl = thumbnail;
            }
            else if (imageUrl.empty()) {
                // image blocks from the server carry their link in "url"
                imageUrl = block.url;
            }

            Ref<NewsPopupLayer> self = this;
            int token = m_token;
            requestTexture(imageUrl, [self, token](CCTexture2D* texture) mutable {
                if (!self || self->m_closed) return;
                if (self->m_token != token) return;
                self->showMedia(texture);
            });
        }

        void showMedia(CCTexture2D* texture) {
            auto holder = m_mediaHolder;
            if (!holder || !holder->getParent()) return;

            holder->removeAllChildrenWithCleanup(true);

            float contentW = m_scrollW - 20.f;

            if (!texture) {
                auto label = CCLabelBMFont::create("Could not load image.", "bigFont.fnt");
                label->setScale(0.4f);
                label->setColor(ccc3(190, 190, 190));
                label->setPosition(ccp(contentW / 2.f, m_mediaHeight / 2.f));
                holder->addChild(label, 1);
                return;
            }

            auto size = texture->getContentSize();
            if (size.width <= 0.f || size.height <= 0.f) return;

            if (m_mediaBlock.type == NewsBlock::Type::Video) {
                // YouTube's hqdefault thumbnail puts a 16:9 picture in a 4:3 frame
                // with black bars; crop them so the preview shows the actual video
                float srcH = size.height;
                if (srcH > size.width * 9.f / 16.f) srcH = size.width * 9.f / 16.f;

                auto sprite = CCSprite::createWithTexture(texture);
                sprite->setTextureRect(CCRect(
                    0.f, (size.height - srcH) / 2.f, size.width, srcH
                ));
                float scale = contentW / size.width;
                sprite->setScale(scale);
                float h = srcH * scale;

                if (std::abs(h - m_mediaHeight) > 0.5f) {
                    m_mediaHeight = h;
                    relayout();
                }

                m_mediaUrl = m_mediaBlock.url;

                // a plain CCMenuItemSprite: pressing it must not play the
                // CCMenuItemSpriteExtra zoom animation
                auto item = CCMenuItemSprite::create(sprite, nullptr, this, menu_selector(NewsPopupLayer::onMediaClick));
                item->setContentSize(CCSize(contentW, h));

                if (auto badge = playBadgeSprite()) {
                    auto badgeSize = badge->getContentSize();
                    if (badgeSize.width > 0.f) {
                        float targetW = std::min(contentW * 0.22f, 64.f);
                        badge->setScale(targetW / badgeSize.width);
                        badge->setPosition(ccp(contentW / 2.f, h / 2.f));
                    }
                    item->addChild(badge, 1);
                }

                auto menu = CCMenu::create();
                menu->setPosition(ccp(contentW / 2.f, h / 2.f));
                menu->addChild(item);
                holder->addChild(menu, 1);
                return;
            }

            auto sprite = CCSprite::createWithTexture(texture);
            float scale = contentW / size.width;
            float h = size.height * scale;
            sprite->setScale(scale);
            sprite->setAnchorPoint(ccp(0.5f, 1.f));

            if (std::abs(h - m_mediaHeight) > 0.5f) {
                m_mediaHeight = h;
                relayout();
            }
            sprite->setPosition(ccp(contentW / 2.f, m_mediaHeight));
            holder->addChild(sprite, 1);
        }

        ScrollLayer* m_scroll = nullptr;
        CCMenu* m_navMenu = nullptr;
        CCMenuItemSpriteExtra* m_prev = nullptr;
        CCMenuItemSpriteExtra* m_next = nullptr;
        CCLabelBMFont* m_pageLabel = nullptr;
        float m_popupW = 0.f;
        float m_popupH = 0.f;
        float m_scrollW = 0.f;
        float m_scrollH = 0.f;
        float m_layoutHeight = 0.f;
        float m_mediaTop = 0.f;
        float m_mediaHeight = 0.f;
        CCNode* m_mediaHolder = nullptr;
        NewsBlock m_mediaBlock;
        int m_index = 0;
        int m_token = 0;
        bool m_closed = false;
        std::string m_mediaUrl;
        std::vector<Placement> m_placements;
    };

    void startFetch() {
        if (s_state == FetchState::Loading) return;
        s_state = FetchState::Loading;
        if (s_popup) s_popup->rebuild();

        s_requests.spawn(
            "JustLand news",
            web::WebRequest().get(NEWS_URL),
            [](web::WebResponse response) {
                std::vector<NewsEntry> entries;
                bool ok = response.ok() && parseEntries(response.string().unwrapOr(""), entries);
                if (ok) {
                    s_entries = std::move(entries);
                    s_state = FetchState::Ready;
                }
                else {
                    // keep the last good feed when a refresh fails
                    s_state = s_entries.empty() ? FetchState::Failed : FetchState::Ready;
                }
                if (s_popup) s_popup->rebuild();
                refreshMenuBadge();
            }
        );
    }
}

namespace News {
    void open() {
        if (s_popup) return;
        auto scene = CCDirector::sharedDirector()->getRunningScene();
        if (!scene) return;

        auto popup = NewsPopupLayer::create();
        if (!popup) return;

        s_popup = popup;
        popup->show();

        if (s_state != FetchState::Ready) {
            startFetch();
        }
    }

    void refresh() {
        if (s_state == FetchState::Loading) return;
        startFetch();
    }

    bool hasUnreadNews() {
        return latestNewsId() > lastReadNewsId();
    }
}
