#include "News.hpp"

#include <Geode/Geode.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/web.hpp>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

using namespace geode::prelude;

namespace {
    constexpr int NEWS_Z = 10000;
    constexpr float FADE_TIME = 0.3f;
    constexpr auto NEWS_URL = "https://gdps.justland.fun/getNews";

    struct NewsEntry {
        std::string title;
        std::string subtitle;
        std::string body;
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

    CCLayer* s_page = nullptr;

    class NewsPage;
    NewsPage* s_current = nullptr;

    void closeNews();
    void startFetch();

    // the main menu underneath is switched off while the news page is open
    void setMenusEnabled(CCNode* node, bool enabled) {
        if (auto menu = typeinfo_cast<CCMenu*>(node)) menu->setEnabled(enabled);
        if (auto children = node->getChildren()) {
            for (auto child : CCArrayExt<CCNode*>(children)) setMenusEnabled(child, enabled);
        }
    }

    std::string stringField(matjson::Value obj, char const* key) {
        if (!obj.contains(key)) return "";
        return obj[key].asString().unwrapOr("");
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
            entry.body = stringField(item, "body");
            if (entry.title.empty() && entry.body.empty()) continue;
            out.push_back(std::move(entry));
        }
        return true;
    }

    // the same arrow as the back button; the right one is the left one flipped
    CCNode* arrowSprite(bool flipped) {
        auto sprite = CCSprite::createWithSpriteFrameName("GJ_arrow_03_001.png");
        if (!sprite) {
            return ButtonSprite::create(flipped ? ">" : "<", "bigFont.fnt", "GJ_button_01.png", 0.8f);
        }
        sprite->setFlipX(flipped);
        return sprite;
    }

    class NewsPage : public CCLayerGradient {
    public:
        static NewsPage* create() {
            auto ret = new NewsPage();
            if (ret->init()) {
                ret->autorelease();
                return ret;
            }
            delete ret;
            return nullptr;
        }

        bool init() {
            // same look as the credits page
            if (!CCLayerGradient::initWithColor(ccc4(76, 26, 122, 255), ccc4(0, 0, 0, 255))) return false;

            auto winSize = CCDirector::sharedDirector()->getWinSize();

            auto title = CCLabelBMFont::create("JustLand News", "bigFont.fnt");
            title->setScale(0.8f);
            title->setPosition(ccp(winSize.width / 2, winSize.height - 45.f));
            this->addChild(title, 1);

            m_content = CCNode::create();
            this->addChild(m_content, 1);

            m_pageLabel = CCLabelBMFont::create("", "bigFont.fnt");
            m_pageLabel->setScale(0.5f);
            m_pageLabel->setPosition(ccp(winSize.width / 2, 32.f));
            this->addChild(m_pageLabel, 2);

            m_prev = CCMenuItemSpriteExtra::create(arrowSprite(false), this, menu_selector(NewsPage::onPrev));
            m_prev->setPosition(ccp(-46.f, 0.f));
            m_next = CCMenuItemSpriteExtra::create(arrowSprite(true), this, menu_selector(NewsPage::onNext));
            m_next->setPosition(ccp(46.f, 0.f));
            m_navMenu = CCMenu::create();
            m_navMenu->addChild(m_prev);
            m_navMenu->addChild(m_next);
            m_navMenu->setPosition(ccp(winSize.width / 2, 64.f));
            this->addChild(m_navMenu, 2);

            // back to the main menu
            CCNode* backNode = CCSprite::createWithSpriteFrameName("GJ_arrow_03_001.png");
            if (!backNode) backNode = ButtonSprite::create("Back");
            auto backButton = CCMenuItemSpriteExtra::create(
                backNode,
                this,
                menu_selector(NewsPage::onBack)
            );
            backButton->setScale(0.9f);
            auto menu = CCMenu::create();
            menu->addChild(backButton);
            menu->setPosition(ccp(32.f, winSize.height - 32.f));
            this->addChild(menu, 2);

            rebuild();
            return true;
        }

        void onBack(CCObject*) {
            closeNews();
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

        // redraws the page for the current fetch state and news post
        void rebuild() {
            if (!m_content) return;

            m_content->removeAllChildrenWithCleanup(true);
            m_index = std::clamp(m_index, 0, std::max(0, static_cast<int>(s_entries.size()) - 1));

            bool hasNav = false;

            if (s_state == FetchState::Idle || s_state == FetchState::Loading) {
                addCenterLabel("Loading news...");
            }
            else if (s_state == FetchState::Failed) {
                addCenterLabel("Could not load news.");
                addRetryButton();
            }
            else if (s_entries.empty()) {
                addCenterLabel("No news yet.");
            }
            else {
                showEntry(s_entries[m_index]);
                m_pageLabel->setString(fmt::format("{} / {}", m_index + 1, s_entries.size()).c_str());
                hasNav = true;
            }

            m_navMenu->setVisible(hasNav);
            m_pageLabel->setVisible(hasNav);
            if (hasNav) {
                bool hasPrev = m_index > 0;
                bool hasNext = static_cast<size_t>(m_index + 1) < s_entries.size();
                m_prev->setEnabled(hasPrev);
                m_next->setEnabled(hasNext);
                m_prev->setOpacity(hasPrev ? 255 : 110);
                m_next->setOpacity(hasNext ? 255 : 110);
            }
        }

    private:
        void addCenterLabel(std::string const& text) {
            auto winSize = CCDirector::sharedDirector()->getWinSize();
            auto label = CCLabelBMFont::create(text.c_str(), "bigFont.fnt");
            label->setScale(0.6f);
            label->setPosition(ccp(winSize.width / 2.f, winSize.height / 2.f));
            m_content->addChild(label, 1);
        }

        void addRetryButton() {
            auto winSize = CCDirector::sharedDirector()->getWinSize();
            auto sprite = ButtonSprite::create("Retry", "bigFont.fnt", "GJ_button_01.png", 0.8f);
            auto button = CCMenuItemSpriteExtra::create(sprite, this, menu_selector(NewsPage::onRetry));
            auto menu = CCMenu::create();
            menu->addChild(button);
            menu->setPosition(ccp(winSize.width / 2.f, winSize.height / 2.f - 48.f));
            m_content->addChild(menu, 1);
        }

        // title, optional subtitle and the wrapped body text, laid out from the top
        void showEntry(NewsEntry const& entry) {
            auto winSize = CCDirector::sharedDirector()->getWinSize();
            float width = winSize.width * 0.84f;
            float y = winSize.height - 78.f;

            if (!entry.title.empty()) {
                auto label = CCLabelBMFont::create(entry.title.c_str(), "bigFont.fnt");
                label->setAnchorPoint(ccp(0.5f, 1.f));
                label->setScale(0.7f);
                label->setWidth(width);
                label->setAlignment(kCCTextAlignmentCenter);
                label->setPosition(ccp(winSize.width / 2.f, y));
                m_content->addChild(label, 1);
                y -= label->getContentSize().height * label->getScale() + 6.f;
            }

            if (!entry.subtitle.empty()) {
                auto label = CCLabelBMFont::create(entry.subtitle.c_str(), "bigFont.fnt");
                label->setAnchorPoint(ccp(0.5f, 1.f));
                label->setScale(0.4f);
                label->setWidth(width);
                label->setAlignment(kCCTextAlignmentCenter);
                label->setColor(ccc3(190, 190, 190));
                label->setPosition(ccp(winSize.width / 2.f, y));
                m_content->addChild(label, 1);
                y -= label->getContentSize().height * label->getScale() + 12.f;
            }

            if (!entry.body.empty()) {
                auto label = CCLabelBMFont::create(entry.body.c_str(), "bigFont.fnt");
                label->setAnchorPoint(ccp(0.5f, 1.f));
                label->setScale(0.5f);
                label->setWidth(width);
                label->setAlignment(kCCTextAlignmentCenter);
                label->setPosition(ccp(winSize.width / 2.f, y));
                m_content->addChild(label, 1);
            }
        }

        CCNode* m_content = nullptr;
        CCMenu* m_navMenu = nullptr;
        CCMenuItemSpriteExtra* m_prev = nullptr;
        CCMenuItemSpriteExtra* m_next = nullptr;
        CCLabelBMFont* m_pageLabel = nullptr;
        int m_index = 0;
    };

    void closeNews() {
        auto page = s_page;
        if (!page) return;
        s_page = nullptr;
        s_current = nullptr;

        auto scene = page->getParent();
        if (!scene) {
            page->removeFromParentAndCleanup(true);
            return;
        }

        auto winSize = CCDirector::sharedDirector()->getWinSize();

        // same fade out as the credits page
        auto cover = CCLayerColor::create(ccc4(0, 0, 0, 255), winSize.width, winSize.height);
        cover->setOpacity(0);
        scene->addChild(cover, NEWS_Z + 2);

        Ref<CCNode> pageRef = page;
        cover->runAction(CCSequence::create(
            CCFadeTo::create(FADE_TIME, 255),
            CallFuncExt::create([pageRef] { pageRef->removeFromParentAndCleanup(true); }),
            CCFadeTo::create(FADE_TIME, 0),
            CallFuncExt::create([scene, cover] {
                setMenusEnabled(scene, true);
                cover->removeFromParentAndCleanup(true);
            }),
            nullptr
        ));
    }

    void startFetch() {
        if (s_state == FetchState::Loading) return;
        s_state = FetchState::Loading;
        if (s_current) s_current->rebuild();

        s_requests.spawn(
            "JustLand news",
            web::WebRequest().get(NEWS_URL),
            [](web::WebResponse response) {
                std::vector<NewsEntry> entries;
                bool ok = response.ok() && parseEntries(response.string().unwrapOr(""), entries);
                queueInMainThread([entries = std::move(entries), ok] {
                    s_entries = entries;
                    s_state = ok ? FetchState::Ready : FetchState::Failed;
                    if (s_current) s_current->rebuild();
                });
            }
        );
    }
}

namespace News {
    void open() {
        if (s_page) return;
        auto director = CCDirector::sharedDirector();
        auto scene = director->getRunningScene();
        if (!scene) return;

        auto page = NewsPage::create();
        if (!page) return;

        auto winSize = director->getWinSize();
        s_page = page;
        s_current = page;
        // switch the menu off before the page joins the scene, so its own buttons stay active
        setMenusEnabled(scene, false);

        // the page joins the scene only after the fade, so keep it alive until then
        Ref<CCNode> pageRef = page;

        auto cover = CCLayerColor::create(ccc4(0, 0, 0, 255), winSize.width, winSize.height);
        cover->setOpacity(0);
        scene->addChild(cover, NEWS_Z + 1);

        cover->runAction(CCSequence::create(
            CCFadeTo::create(FADE_TIME, 255),
            CallFuncExt::create([scene, pageRef] { scene->addChild(pageRef, NEWS_Z); }),
            CCFadeTo::create(FADE_TIME, 0),
            CallFuncExt::create([cover] { cover->removeFromParentAndCleanup(true); }),
            nullptr
        ));

        if (s_state != FetchState::Ready) {
            startFetch();
        }
    }
}
