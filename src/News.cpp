#include "News.hpp"

#include "EmbeddedImage.hpp"
#include "IntroAssets.hpp"

#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/web.hpp>

#include <algorithm>
#include <map>
#include <string>
#include <utility>
#include <vector>

using namespace geode::prelude;

namespace {
    constexpr auto NEWS_URL = "https://gdps.justland.fun/getNews";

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

    std::string stringField(matjson::Value obj, char const* key) {
        if (!obj.contains(key)) return "";
        return obj[key].asString().unwrapOr("");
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
                    if (block.type != NewsBlock::Type::Text && block.url.empty()) continue;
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
        if (auto known = s_textures.find(url); known != s_textures.end()) {
            onReady(known->second);
            return;
        }

        geode::async::spawn(
            web::WebRequest().get(url),
            [url, onReady = std::move(onReady)](web::WebResponse response) mutable {
                if (!response.ok()) return;
                auto texture = textureFromBytes(response.data());
                if (!texture) return;
                s_textures.emplace(url, texture);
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
            // so its children are positioned from the popup's bottom-left corner
            CCPoint center = ccp(m_popupW / 2.f, m_popupH / 2.f);

            // page counter between the arrows at the bottom, like RobTop's news
            m_pageLabel = CCLabelBMFont::create("", "bigFont.fnt");
            m_pageLabel->setScale(0.5f);
            m_pageLabel->setAnchorPoint(ccp(0.5f, 0.5f));
            m_pageLabel->setPosition(ccp(m_popupW / 2.f, 20.f));
            m_mainLayer->addChild(m_pageLabel, 2);

            // text area, in coordinates relative to the middle of the popup;
            // the bottom 44 units are kept for the paging arrows
            m_contentLeft = -m_popupW / 2.f + 18.f;
            m_contentWidth = m_popupW - 36.f;
            m_contentTop = m_popupH / 2.f - 34.f;
            m_contentBottom = -m_popupH / 2.f + 44.f;

            m_content = CCNode::create();
            m_content->setPosition(center);
            m_mainLayer->addChild(m_content, 3);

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
            if (!m_content) return;

            m_content->removeAllChildrenWithCleanup(true);
            m_token++;
            m_mediaUrl.clear();
            m_index = std::clamp(m_index, 0, std::max(0, static_cast<int>(s_entries.size()) - 1));

            m_pageLabel->setVisible(false);
            m_navMenu->setVisible(false);

            if (s_state == FetchState::Idle || s_state == FetchState::Loading) {
                addCenterLabel("Loading news...");
                return;
            }
            if (s_state == FetchState::Failed) {
                addCenterLabel("Could not load news.");
                addRetryButton();
                return;
            }
            if (s_entries.empty()) {
                addCenterLabel("No news yet.");
                return;
            }

            buildEntry(s_entries[m_index]);

            m_pageLabel->setString(fmt::format("{} of {}", m_index + 1, s_entries.size()).c_str());
            m_pageLabel->setVisible(true);
            m_navMenu->setVisible(true);
            bool hasPrev = m_index > 0;
            bool hasNext = static_cast<size_t>(m_index + 1) < s_entries.size();
            m_prev->setEnabled(hasPrev);
            m_next->setEnabled(hasNext);
            m_prev->setOpacity(hasPrev ? 255 : 110);
            m_next->setOpacity(hasNext ? 255 : 110);
        }

    private:
        float contentCenterY() const {
            return (m_contentTop + m_contentBottom) / 2.f;
        }

        void addCenterLabel(std::string const& text) {
            auto label = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
            label->setScale(0.6f);
            label->setPosition(ccp(0.f, contentCenterY()));
            m_content->addChild(label, 1);
        }

        void addRetryButton() {
            auto sprite = ButtonSprite::create("Retry", "bigFont.fnt", "GJ_button_01.png", 0.8f);
            auto button = CCMenuItemSpriteExtra::create(sprite, this, menu_selector(NewsPopupLayer::onRetry));
            auto menu = CCMenu::create();
            menu->addChild(button);
            menu->setPosition(ccp(0.f, contentCenterY() - 46.f));
            m_content->addChild(menu, 1);
        }

        // date line, title, text blocks, then one image or video preview
        void buildEntry(NewsEntry const& entry) {
            float left = m_contentLeft;
            float width = m_contentWidth;
            float y = m_contentTop;

            if (!entry.subtitle.empty()) {
                auto label = CCLabelBMFont::create(entry.subtitle.c_str(), "bigFont.fnt");
                label->setAnchorPoint(ccp(0.f, 1.f));
                label->setScale(0.4f);
                label->setColor(ccc3(255, 170, 60));
                // setWidth works in unscaled text units, so divide by the scale
                label->setWidth(width / 0.4f);
                label->setAlignment(kCCTextAlignmentLeft);
                label->setPosition(ccp(left, y));
                m_content->addChild(label, 1);
                y -= label->getContentSize().height * 0.4f + 6.f;
            }

            if (!entry.title.empty()) {
                auto label = CCLabelBMFont::create(entry.title.c_str(), "bigFont.fnt");
                label->setAnchorPoint(ccp(0.f, 1.f));
                label->setScale(0.6f);
                label->setWidth(width / 0.6f);
                label->setAlignment(kCCTextAlignmentLeft);
                label->setPosition(ccp(left, y));
                m_content->addChild(label, 1);
                y -= label->getContentSize().height * 0.6f + 8.f;
            }

            for (auto const& block : entry.blocks) {
                if (block.type != NewsBlock::Type::Text) continue;
                auto label = CCLabelBMFont::create(block.text.c_str(), "bigFont.fnt");
                label->setAnchorPoint(ccp(0.f, 1.f));
                label->setScale(0.5f);
                label->setWidth(width / 0.5f);
                label->setAlignment(kCCTextAlignmentLeft);
                label->setPosition(ccp(left, y));
                m_content->addChild(label, 1);
                y -= label->getContentSize().height * 0.5f + 6.f;
            }

            float mediaTop = y - 4.f;
            float maxH = mediaTop - m_contentBottom - 8.f;
            if (maxH < 30.f) return;

            for (auto const& block : entry.blocks) {
                if (block.type == NewsBlock::Type::Text) continue;
                addMedia(block, mediaTop, width, maxH);
                break;
            }
        }

        void addMedia(NewsBlock const& block, float top, float maxW, float maxH) {
            std::string imageUrl = block.image;
            if (imageUrl.empty() && block.type == NewsBlock::Type::Video) {
                imageUrl = youTubeThumbnail(block.url);
            }
            if (imageUrl.empty()) return;

            auto holder = CCNode::create();
            holder->setAnchorPoint(ccp(0.5f, 1.f));
            holder->setPosition(ccp(0.f, top));
            m_content->addChild(holder, 1);

            auto waiting = CCLabelBMFont::create("Loading image...", "bigFont.fnt");
            waiting->setScale(0.4f);
            waiting->setPosition(ccp(0.f, -14.f));
            holder->addChild(waiting);

            Ref<NewsPopupLayer> self = this;
            int token = m_token;
            std::string mediaUrl = block.type == NewsBlock::Type::Video ? block.url : "";

            requestTexture(imageUrl, [self, holder, token, block, mediaUrl, maxW, maxH](CCTexture2D* texture) {
                if (!self || s_popup != static_cast<NewsPopupLayer*>(self)) return;
                if (self->m_token != token) return;
                self->showMedia(holder, block.type, mediaUrl, texture, maxW, maxH);
            });
        }

        void showMedia(CCNode* holder, NewsBlock::Type type, std::string const& mediaUrl, CCTexture2D* texture,
                       float maxW, float maxH) {
            if (!holder || !holder->getParent()) return;
            holder->removeAllChildrenWithCleanup(true);
            if (!texture) return;

            auto size = texture->getContentSize();
            if (size.width <= 0.f || size.height <= 0.f) return;

            float scale = std::min({ maxW / size.width, maxH / size.height, 1.f });
            float w = size.width * scale;
            float h = size.height * scale;

            if (type != NewsBlock::Type::Video) {
                auto sprite = CCSprite::createWithTexture(texture);
                sprite->setScale(scale);
                sprite->setAnchorPoint(ccp(0.5f, 1.f));
                sprite->setPosition(ccp(0.f, 0.f));
                holder->addChild(sprite, 1);
                return;
            }

            // the preview is clickable and opens the video in the browser
            m_mediaUrl = mediaUrl;

            auto sprite = CCSprite::createWithTexture(texture);
            sprite->setScale(scale);

            auto item = CCMenuItemSpriteExtra::create(sprite, this, menu_selector(NewsPopupLayer::onMediaClick));
            item->setContentSize(CCSize(w, h));

            if (auto badge = makeEmbeddedSprite(NEWS_PLAY_PNG, sizeof(NEWS_PLAY_PNG))) {
                auto badgeSize = badge->getContentSize();
                if (badgeSize.height > 0.f) badge->setScale(h * 0.28f / badgeSize.height);
                badge->setPosition(ccp(w / 2.f, h / 2.f));
                item->addChild(badge, 1);
            }

            auto menu = CCMenu::create();
            menu->setPosition(ccp(0.f, -h / 2.f));
            menu->addChild(item);
            holder->addChild(menu, 1);
        }

        CCNode* m_content = nullptr;
        CCMenu* m_navMenu = nullptr;
        CCMenuItemSpriteExtra* m_prev = nullptr;
        CCMenuItemSpriteExtra* m_next = nullptr;
        CCLabelBMFont* m_pageLabel = nullptr;
        float m_popupW = 0.f;
        float m_popupH = 0.f;
        float m_contentLeft = 0.f;
        float m_contentWidth = 0.f;
        float m_contentTop = 0.f;
        float m_contentBottom = 0.f;
        int m_index = 0;
        int m_token = 0;
        std::string m_mediaUrl;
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
                s_entries = std::move(entries);
                s_state = ok ? FetchState::Ready : FetchState::Failed;
                if (s_popup) s_popup->rebuild();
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
}
