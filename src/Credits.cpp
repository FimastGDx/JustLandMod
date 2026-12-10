#include "Credits.hpp"

#include "EmbeddedImage.hpp"
#include "IntroAssets.hpp"

#include <Geode/Geode.hpp>
#include <Geode/ui/NineSlice.hpp>

#include <algorithm>

using namespace geode::prelude;

namespace {
    constexpr int CREDITS_Z = 10000;
    constexpr float FADE_TIME = 0.3f;

    CCLayer* s_page = nullptr;

    struct CreditsCard {
        unsigned char const* avatar;
        size_t avatarSize;
        char const* name;
        char const* role;
    };

    CreditsCard const CREDITS_CARDS[] = {
        { CREDITS_GLORIUS_PNG, sizeof(CREDITS_GLORIUS_PNG), "Glorius", "JustLand Owner & Main Developer" },
        { CREDITS_FIMASTGD_PNG, sizeof(CREDITS_FIMASTGD_PNG), "FimastGD", "JustLand Co-Owner & GDPS Main Developer" },
        { CREDITS_DECOLOCA_PNG, sizeof(CREDITS_DECOLOCA_PNG), "DecoLoca", "JustLand Co-Owner & Minecraft server main developer" },
    };

    // one card: the avatar on top, the name and the role in the gold font below
    void addCard(CCNode* parent, CreditsCard const& info, float width, float x, float yCenter) {
        // the nickname uses the standard white Pusab font, the role below stays gold
        auto name = CCLabelBMFont::create(info.name, "bigFont.fnt");
        name->setAnchorPoint(ccp(0.5f, 0.5f));
        name->setScale(0.55f);

        auto role = CCLabelBMFont::create(info.role, "goldFont.fnt");
        role->setAnchorPoint(ccp(0.5f, 0.5f));
        role->setScale(0.4f);
        role->setWidth(width * 0.86f);
        role->setAlignment(kCCTextAlignmentCenter);

        auto avatar = makeEmbeddedSprite(info.avatar, info.avatarSize);
        float avatarSize = width * 0.42f;

        constexpr float pad = 10.f;
        float nameH = name->getContentSize().height * name->getScale();
        float roleH = role->getContentSize().height * role->getScale();
        float height = pad + avatarSize + 6.f + nameH + 4.f + roleH + pad;

        auto card = CCNode::create();
        card->setContentSize(CCSize(width, height));
        card->setAnchorPoint(ccp(0.5f, 0.5f));
        card->setPosition(ccp(x, yCenter));

        // same background as Geode's own dark purple popups
        if (auto panel = NineSlice::create("geode.loader/GE_square01.png")) {
            panel->setContentSize(CCSize(width, height));
            panel->setPosition(ccp(width / 2.f, height / 2.f));
            card->addChild(panel);
        }
        else if (auto panel = CCScale9Sprite::create("GJ_square01.png")) {
            panel->setContentSize(CCSize(width, height));
            panel->setPosition(ccp(width / 2.f, height / 2.f));
            panel->setColor(ccc3(150, 150, 150));
            panel->setOpacity(200);
            card->addChild(panel);
        }

        if (avatar) {
            auto size = avatar->getContentSize();
            avatar->setScale(avatarSize / std::max(size.width, size.height));
            avatar->setPosition(ccp(width / 2.f, height - pad - avatarSize / 2.f));
            card->addChild(avatar, 1);
        }

        name->setPosition(ccp(width / 2.f, pad + roleH + 4.f + nameH / 2.f));
        card->addChild(name, 1);

        role->setPosition(ccp(width / 2.f, pad + roleH / 2.f));
        card->addChild(role, 1);

        parent->addChild(card);
    }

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
        if (!scene) {
            page->removeFromParentAndCleanup(true);
            return;
        }

        auto winSize = CCDirector::sharedDirector()->getWinSize();

        // fade out the same way the page fades in: black in, page gone, black out
        auto cover = CCLayerColor::create(ccc4(0, 0, 0, 255), winSize.width, winSize.height);
        cover->setOpacity(0);
        scene->addChild(cover, CREDITS_Z + 2);

        Ref<CCNode> pageRef = page;
        cover->runAction(CCSequence::create(
            CCFadeTo::create(FADE_TIME, 255),
            CallFuncExt::create([scene, pageRef] { pageRef->removeFromParentAndCleanup(true); }),
            CCFadeTo::create(FADE_TIME, 0),
            CallFuncExt::create([scene, cover] {
                setMenusEnabled(scene, true);
                cover->removeFromParentAndCleanup(true);
            }),
            nullptr
        ));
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

            // three cards in a row
            float margin = winSize.width * 0.05f;
            float gap = winSize.width * 0.025f;
            float cardWidth = (winSize.width - margin * 2.f - gap * 2.f) / 3.f;
            float rowY = winSize.height * 0.40f;
            for (size_t i = 0; i < sizeof(CREDITS_CARDS) / sizeof(CREDITS_CARDS[0]); i++) {
                float x = margin + cardWidth / 2.f + i * (cardWidth + gap);
                addCard(this, CREDITS_CARDS[i], cardWidth, x, rowY);
            }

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
