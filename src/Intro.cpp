#include "Intro.hpp"

#include "EmbeddedImage.hpp"
#include "IntroAssets.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/DialogLayer.hpp>
#include <Geode/modify/DialogObject.hpp>
#include <Geode/cocos/layers_scenes_transitions_nodes/CCTransition.h>

#include <algorithm>

namespace {
    constexpr auto SEEN_KEY = "intro-seen";
    constexpr float FADE_TIME = 0.8f;
    constexpr float DIALOGUE_DELAY = 0.8f;

    CCScene* s_menuScene = nullptr;  // the main menu, kept while the intro plays
    bool s_dialogueActive = false;   // the intro dialogue is on screen: portraits use the intro icon

    // returns to the main menu with a fade
    void finishIntro() {
        Mod::get()->setSavedValue<bool>(SEEN_KEY, true);
        s_dialogueActive = false;
        if (!s_menuScene) return;

        CCDirector::sharedDirector()->replaceScene(CCTransitionFade::create(FADE_TIME, s_menuScene));
        s_menuScene->release();
        s_menuScene = nullptr;
    }

    // closes the intro when the last message of the dialogue is dismissed
    class IntroDialogueDelegate : public CCNode, public DialogDelegate {
    public:
        void dialogClosed(DialogLayer*) {
            finishIntro();
        }
    };

    std::string stringField(matjson::Value obj, char const* key) {
        if (!obj.contains(key)) return "";
        return obj[key].asString().unwrapOr("");
    }

    void showDialogue() {
        std::string text(reinterpret_cast<char const*>(INTRO_LOG_JSON), sizeof(INTRO_LOG_JSON));
        auto parsed = matjson::parse(text);
        if (parsed.isErr()) {
            finishIntro();
            return;
        }

        auto json = parsed.unwrap();
        if (!json.contains("messages") || !json["messages"].isArray()) {
            finishIntro();
            return;
        }

        auto lines = CCArray::create();
        auto messages = json["messages"].asArray().unwrap();
        for (auto m : messages) {
            double scale = m.contains("scale") ? m["scale"].asDouble().unwrapOr(1.0) : 1.0;
            auto dialog = DialogObject::create(
                stringField(m, "name").c_str(),
                stringField(m, "content").c_str(),
                8, // default portrait, replaced by the intro icon
                static_cast<float>(scale),
                false,
                ccc3(255, 255, 255)
            );
            lines->addObject(dialog);
        }

        if (lines->count() == 0) {
            finishIntro();
            return;
        }

        s_dialogueActive = true;
        auto layer = DialogLayer::createWithObjects(lines, 2);
        layer->updateChatPlacement(static_cast<DialogChatPlacement>(0)); // centre
        layer->animateInRandomSide();
        layer->addToMainScene();

        auto delegate = new IntroDialogueDelegate();
        delegate->autorelease();
        layer->addChild(delegate);
        layer->m_delegate = delegate;
    }

    void start() {
        auto director = CCDirector::sharedDirector();
        auto menu = director->getRunningScene();
        if (!menu) return;

        menu->retain();
        s_menuScene = menu;

        auto winSize = director->getWinSize();
        auto scene = CCScene::create();

        // background covers the whole screen
        if (auto bg = makeEmbeddedSprite(INTRO_BG_PNG, sizeof(INTRO_BG_PNG))) {
            auto size = bg->getContentSize();
            bg->setScale(std::max(winSize.width / size.width, winSize.height / size.height));
            bg->setPosition(ccp(winSize.width / 2, winSize.height / 2));
            scene->addChild(bg, 0);
        }

        // black vignette over the edges hides the borders of the background
        if (auto vignette = makeEmbeddedSprite(INTRO_VIGNETTE_PNG, sizeof(INTRO_VIGNETTE_PNG))) {
            auto size = vignette->getContentSize();
            vignette->setScaleX(winSize.width / size.width);
            vignette->setScaleY(winSize.height / size.height);
            vignette->setPosition(ccp(winSize.width / 2, winSize.height / 2));
            scene->addChild(vignette, 1);
        }

        director->replaceScene(CCTransitionFade::create(FADE_TIME, scene));
        scene->runAction(CCSequence::create(
            CCDelayTime::create(FADE_TIME + DIALOGUE_DELAY),
            CallFuncExt::create([] { showDialogue(); }),
            nullptr
        ));
    }
}

// while the intro dialogue is on screen, the portrait is the intro icon
class $modify(IntroPortraitLayer, DialogLayer) {
    void displayDialogObject(DialogObject* obj) {
        DialogLayer::displayDialogObject(obj);
        if (!s_dialogueActive || !m_characterSprite) return;

        m_characterSprite->setVisible(false);
        m_mainLayer->removeChildByID("intro-portrait");

        auto icon = makeEmbeddedSprite(INTRO_ICON_PNG, sizeof(INTRO_ICON_PNG));
        if (!icon) return;

        // fit the icon into the box of the default portrait
        auto box = m_characterSprite->getContentSize();
        auto iconSize = icon->getContentSize();
        float scale = std::min(box.width / iconSize.width, box.height / iconSize.height) * m_characterSprite->getScale();
        icon->setID("intro-portrait");
        icon->setScale(scale);
        icon->setPosition(m_characterSprite->getPosition());
        icon->setZOrder(4);
        m_mainLayer->addChild(icon);
    }
};

namespace Intro {
    void startIfNeeded() {
        if (Mod::get()->getSavedValue<bool>(SEEN_KEY, false)) return;
        start();
    }

    void resetSeen() {
        Mod::get()->setSavedValue<bool>(SEEN_KEY, false);
    }
}
