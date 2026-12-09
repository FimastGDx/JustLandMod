#include "Intro.hpp"

#include "EmbeddedImage.hpp"
#include "IntroAssets.hpp"

#include <Geode/Geode.hpp>
#include <Geode/modify/DialogLayer.hpp>
#include <Geode/modify/DialogObject.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <string>

namespace {
    constexpr auto SEEN_KEY = "intro-seen";
    constexpr float FADE_TIME = 0.8f;
    constexpr float DIALOGUE_DELAY = 0.8f;
    constexpr int INTRO_Z = 10000;

    CCLayer* s_intro = nullptr;      // the intro layer over the main menu while it plays
    bool s_dialogueActive = false;   // the intro dialogue is on screen: portraits use the intro icon

    // the main menu keeps running underneath; its buttons are switched off while the intro plays
    void setMenusEnabled(CCNode* node, bool enabled) {
        if (auto menu = typeinfo_cast<CCMenu*>(node)) menu->setEnabled(enabled);
        if (auto children = node->getChildren()) {
            for (auto child : CCArrayExt<CCNode*>(children)) setMenusEnabled(child, enabled);
        }
    }

    void setMenuMusicPaused(bool paused) {
        if (auto engine = FMODAudioEngine::sharedEngine()) {
            if (auto channel = engine->m_backgroundMusicChannel) channel->setPaused(paused);
        }
    }

    constexpr auto MENU_MUSIC = "menuLoop.mp3";
    constexpr float INTRO_MUSIC_VOLUME = 0.3f;

    // FMOD plays from a file, so the embedded track is written to the mod's temp folder first
    std::string introMusicPath() {
        auto dir = Mod::get()->getTempDir();
        (void)file::createDirectoryAll(dir).err();
        auto path = dir / "introMusic.ogg";
        std::ofstream out(path.string(), std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<char const*>(INTRO_MUSIC_OGG), sizeof(INTRO_MUSIC_OGG));
        return path.string();
    }

    // the intro track on the background channel, at 30 % volume
    void playIntroMusic() {
        auto engine = FMODAudioEngine::sharedEngine();
        if (!engine) return;
        auto path = introMusicPath();
        engine->playMusic(path.c_str(), true, 0.f, 0);
        if (auto channel = engine->m_backgroundMusicChannel) {
            channel->setPaused(false);
            channel->setVolume(INTRO_MUSIC_VOLUME);
        }
    }

    // the main menu track again
    void restoreMenuMusic() {
        auto engine = FMODAudioEngine::sharedEngine();
        if (!engine) return;
        engine->playMusic(MENU_MUSIC, true, 0.f, 0);
    }

    // fades the intro out to black, removes it and brings the menu back
    void finishIntro() {
        Mod::get()->setSavedValue<bool>(SEEN_KEY, true);
        s_dialogueActive = false;

        auto intro = s_intro;
        if (!intro) return;
        auto scene = intro->getParent();
        if (!scene) return;

        auto director = CCDirector::sharedDirector();
        auto winSize = director->getWinSize();
        auto curtain = CCLayerColor::create(ccc4(0, 0, 0, 255), winSize.width, winSize.height);
        curtain->setOpacity(0);
        scene->addChild(curtain, INTRO_Z + 1);

        curtain->runAction(CCSequence::create(
            CCFadeTo::create(FADE_TIME, 255),
            CallFuncExt::create([intro, scene] {
                intro->removeFromParentAndCleanup(true);
                s_intro = nullptr;
                setMenusEnabled(scene, true);
                restoreMenuMusic();
            }),
            CCFadeTo::create(FADE_TIME, 0),
            CallFuncExt::create([curtain] {
                curtain->removeFromParentAndCleanup(true);
            }),
            nullptr
        ));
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

    // GD rich text only knows fixed letter colors. These are approximate RGB values of those tags.
    struct TagColor {
        char const* tag;
        int r, g, b;
    };
    constexpr TagColor GD_COLOR_TAGS[] = {
        {"cr", 255, 64, 64},    // red
        {"cg", 64, 255, 64},    // green
        {"cb", 64, 64, 255},    // blue
        {"cy", 255, 255, 64},   // yellow
        {"co", 255, 160, 32},   // orange
        {"cl", 64, 200, 255},   // light blue
        {"cp", 200, 64, 255},   // purple
        {"cc", 64, 255, 255},   // cyan
        {"cx", 255, 0, 0},      // bright red
    };

    // the closest fixed tag to an RGB color
    std::string nearestColorTag(int r, int g, int b) {
        auto best = GD_COLOR_TAGS[0];
        long bestDist = -1;
        for (auto const& c : GD_COLOR_TAGS) {
            long dr = c.r - r, dg = c.g - g, db = c.b - b;
            long dist = dr * dr + dg * dg + db * db;
            if (bestDist < 0 || dist < bestDist) {
                bestDist = dist;
                best = c;
            }
        }
        return std::string("<") + best.tag + ">";
    }

    // "<#8aff73>" becomes the nearest fixed color tag; "</c>" stays as it is
    std::string approximateHexColors(std::string const& text) {
        std::string out;
        out.reserve(text.size());
        size_t i = 0;
        while (i < text.size()) {
            if (i + 9 <= text.size() && text[i] == '<' && text[i + 1] == '#' && text[i + 8] == '>') {
                auto hex = text.substr(i + 2, 6);
                bool valid = std::all_of(hex.begin(), hex.end(), [](char ch) {
                    return std::isxdigit(static_cast<unsigned char>(ch)) != 0;
                });
                if (valid) {
                    int r = std::stoi(hex.substr(0, 2), nullptr, 16);
                    int g = std::stoi(hex.substr(2, 2), nullptr, 16);
                    int b = std::stoi(hex.substr(4, 2), nullptr, 16);
                    out += nearestColorTag(r, g, b);
                    i += 9;
                    continue;
                }
            }
            out += text[i++];
        }
        return out;
    }

    void showDialogue() {
        auto intro = s_intro;
        if (!intro) return;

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
            auto content = approximateHexColors(stringField(m, "content"));
            auto dialog = DialogObject::create(
                stringField(m, "name").c_str(),
                content.c_str(),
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
        playIntroMusic();
        auto layer = DialogLayer::createWithObjects(lines, 2);
        layer->updateChatPlacement(static_cast<DialogChatPlacement>(0)); // centre

        // "darkblue" in the JSON is the Geode dark blue frame, the same as Custom-Textboxes
        if (auto slice = layer->m_mainLayer->getChildByType<CCScale9Sprite>(0)) {
            if (auto frame = CCSprite::create("geode.loader/GE_square02.png")) {
                auto size = slice->getContentSize();
                slice->setSpriteFrame(frame->displayFrame());
                slice->setContentSize(size);
            }
        }

        layer->animateInRandomSide();
        intro->addChild(layer, 20);

        auto delegate = new IntroDialogueDelegate();
        delegate->autorelease();
        layer->addChild(delegate);
        layer->m_delegate = delegate;
    }

    void start() {
        if (s_intro) return;

        auto director = CCDirector::sharedDirector();
        auto scene = director->getRunningScene();
        if (!scene) return;

        auto winSize = director->getWinSize();
        auto center = ccp(winSize.width / 2, winSize.height / 2);

        auto intro = CCLayer::create();
        s_intro = intro;
        scene->addChild(intro, INTRO_Z);

        // background covers the whole screen; the vignette darkens the edges
        auto bg = makeEmbeddedSprite(INTRO_BG_PNG, sizeof(INTRO_BG_PNG));
        auto vignette = makeEmbeddedSprite(INTRO_VIGNETTE_PNG, sizeof(INTRO_VIGNETTE_PNG));
        if (bg) {
            auto size = bg->getContentSize();
            bg->setScale(std::max(winSize.width / size.width, winSize.height / size.height));
            bg->setPosition(center);
            bg->setOpacity(0);
            intro->addChild(bg, 0);
        }
        if (vignette) {
            auto size = vignette->getContentSize();
            vignette->setScaleX(winSize.width / size.width);
            vignette->setScaleY(winSize.height / size.height);
            vignette->setPosition(center);
            vignette->setOpacity(0);
            intro->addChild(vignette, 1);
        }

        // the screen fades to black, then the background appears and fades in
        auto cover = CCLayerColor::create(ccc4(0, 0, 0, 255), winSize.width, winSize.height);
        cover->setOpacity(0);
        intro->addChild(cover, 2);

        setMenusEnabled(scene, false);
        setMenuMusicPaused(true);

        cover->runAction(CCSequence::create(
            CCFadeTo::create(FADE_TIME, 255),
            CallFuncExt::create([bg, vignette] {
                if (bg) bg->setOpacity(255);
                if (vignette) vignette->setOpacity(255);
            }),
            CCFadeTo::create(FADE_TIME, 0),
            CCDelayTime::create(DIALOGUE_DELAY),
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
