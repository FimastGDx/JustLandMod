#include "Credits.hpp"

#include <Geode/Geode.hpp>

using namespace geode::prelude;

namespace {
    constexpr int CREDITS_Z = 10000;
    constexpr float FADE_TIME = 0.3f;

    CCLayer* s_page = nullptr;

    // the main menu underneath is switched off while the credits page is open
    void setMenusEnabled(CCNode* node, bool enabled) {
        if (auto menu = typeinfo_cast<CCMenu*>(node)) menu->setEnabled(enabled);
        if (auto children = node->getChildren()) {
            for (auto child : CCArrayExt<CCNode*>(children)) setMenusEnabled(child, enabled);
        }
    }

    void closeCredits() {
        auto page = s_page;
        if (!page) return;
        s_page = nullptr;
        auto scene = page->getParent();
        page->removeFromParentAndCleanup(true);
        if (scene) setMenusEnabled(scene, true);
    }

    class CreditsPage : public CCLayerGradient {
    public:
        static CreditsPage* create() {
            auto ret = new CreditsPage();
            if (ret->init()) {
                ret->autorelease();
                return ret;
            }
            delete ret;
            return nullptr;
        }

        bool init() {
            // purple at the top fading to black at the bottom
            if (!CCLayerGradient::initWithColor(ccc4(76, 26, 122, 255), ccc4(0, 0, 0, 255))) return false;

            auto winSize = CCDirector::sharedDirector()->getWinSize();

            auto title = CCLabelBMFont::create("JustLand Credits", "bigFont.fnt");
            title->setScale(0.8f);
            title->setPosition(ccp(winSize.width / 2, winSize.height - 45.f));
            this->addChild(title, 1);

            // back to the main menu
            CCNode* backNode = CCSprite::createWithSpriteFrameName("GJ_arrow_03_001.png");
            if (!backNode) backNode = ButtonSprite::create("Back");
            auto backButton = CCMenuItemSpriteExtra::create(
                backNode,
                this,
                menu_selector(CreditsPage::onBack)
            );
            backButton->setScale(0.9f);
            auto menu = CCMenu::create();
            menu->addChild(backButton);
            menu->setPosition(ccp(32.f, winSize.height - 32.f));
            this->addChild(menu, 2);

            return true;
        }

        void onBack(CCObject*) {
            closeCredits();
        }
    };
}

namespace Credits {
    void open() {
        if (s_page) return;
        auto director = CCDirector::sharedDirector();
        auto scene = director->getRunningScene();
        if (!scene) return;

        auto page = CreditsPage::create();
        if (!page) return;

        auto winSize = director->getWinSize();
        s_page = page;
        // switch the menu off before the page joins the scene, so its own back button stays active
        setMenusEnabled(scene, false);

        // the page joins the scene only after the fade, so keep it alive until then
        Ref<CCNode> pageRef = page;

        // the screen fades to black, the page appears and the black fades out
        auto cover = CCLayerColor::create(ccc4(0, 0, 0, 255), winSize.width, winSize.height);
        cover->setOpacity(0);
        scene->addChild(cover, CREDITS_Z + 1);

        cover->runAction(CCSequence::create(
            CCFadeTo::create(FADE_TIME, 255),
            CallFuncExt::create([scene, pageRef] { scene->addChild(pageRef, CREDITS_Z); }),
            CCFadeTo::create(FADE_TIME, 0),
            CallFuncExt::create([cover] { cover->removeFromParentAndCleanup(true); }),
            nullptr
        ));
    }
}
