#include <Geode/Geode.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

#include "BadgeRow.hpp"
#include "BadgeSettings.hpp"

using namespace geode::prelude;

namespace {
    enum Param {
        kProfileSize,
        kCommentSize,
        kSpacing,
        kOffsetX,
        kOffsetY,
        kParamCount,
    };

    char const* paramName(Param param) {
        switch (param) {
            case kProfileSize: return "Profile size";
            case kCommentSize: return "Comment size";
            case kSpacing: return "Spacing";
            case kOffsetX: return "Offset X";
            case kOffsetY: return "Offset Y";
            default: return "";
        }
    }

    float* paramValue(Param param) {
        auto& settings = JLBadges::badgeSettings();
        switch (param) {
            case kProfileSize: return &settings.profileSize;
            case kCommentSize: return &settings.commentSize;
            case kSpacing: return &settings.spacing;
            case kOffsetX: return &settings.offsetX;
            case kOffsetY: return &settings.offsetY;
            default: return nullptr;
        }
    }

    float paramStep(Param param) {
        return param == kProfileSize || param == kCommentSize ? 2.f : 1.f;
    }

    void clampParam(Param param, float& value) {
        switch (param) {
            case kProfileSize: value = std::clamp(value, 10.f, 96.f); break;
            case kCommentSize: value = std::clamp(value, 8.f, 72.f); break;
            case kSpacing: value = std::clamp(value, 0.f, 32.f); break;
            case kOffsetX:
            case kOffsetY: value = std::clamp(value, -160.f, 160.f); break;
            default: break;
        }
    }

    // Minimal always-on-top panel for tuning the badge layout without rebuilding the mod.
    class BadgeDebugLayer final : public cocos2d::CCLayer {
    public:
        static BadgeDebugLayer* create() {
            auto* layer = new BadgeDebugLayer();
            if (layer && layer->init()) {
                layer->autorelease();
                return layer;
            }
            CC_SAFE_DELETE(layer);
            return nullptr;
        }

        bool init() override {
            if (!CCLayer::init()) return false;

            const auto winSize = CCDirector::sharedDirector()->getWinSize();
            this->setContentSize(winSize);

            constexpr float panelW = 250.f;
            constexpr float rowH = 24.f;
            constexpr float panelH = 20.f + rowH * kParamCount;

            auto* panel = CCNode::create();
            panel->setAnchorPoint({0.f, 0.f});
            panel->setPosition({10.f, 10.f});
            panel->setContentSize({panelW, panelH});
            this->addChild(panel);

            auto* bg = NineSlice::create("square02b_001.png");
            bg->setColor({14, 14, 18});
            bg->setOpacity(230);
            bg->setAnchorPoint({0.f, 0.f});
            bg->setContentSize({panelW, panelH});
            panel->addChild(bg, -1);

            auto* title = CCLabelBMFont::create("Badge debug", "bigFont.fnt");
            title->setScale(0.45f);
            title->setPosition({panelW * 0.5f, panelH - 12.f});
            panel->addChild(title);

            auto* menu = CCMenu::create();
            menu->setPosition({0.f, 0.f});
            panel->addChild(menu);

            for (int i = 0; i < kParamCount; i++) {
                const auto param = static_cast<Param>(i);
                const float y = panelH - 34.f - rowH * i;

                auto* name = CCLabelBMFont::create(paramName(param), "chatFont.fnt");
                name->setAnchorPoint({0.f, 0.5f});
                name->setScale(0.55f);
                name->setPosition({8.f, y});
                panel->addChild(name);

                auto* minus = ButtonSprite::create("-", "bigFont.fnt", "GJ_button_01.png", 0.5f);
                auto* minusItem = CCMenuItemSpriteExtra::create(
                    minus, this, menu_selector(BadgeDebugLayer::onStep)
                );
                minusItem->setTag(i * 2);
                minusItem->setPosition({panelW - 92.f, y});
                menu->addChild(minusItem);

                auto* value = CCLabelBMFont::create("0", "bigFont.fnt");
                value->setAnchorPoint({0.5f, 0.5f});
                value->setScale(0.4f);
                value->setPosition({panelW - 66.f, y});
                panel->addChild(value);
                m_values[i] = value;

                auto* plus = ButtonSprite::create("+", "bigFont.fnt", "GJ_button_01.png", 0.5f);
                auto* plusItem = CCMenuItemSpriteExtra::create(
                    plus, this, menu_selector(BadgeDebugLayer::onStep)
                );
                plusItem->setTag(i * 2 + 1);
                plusItem->setPosition({panelW - 20.f, y});
                menu->addChild(plusItem);
            }

            this->refreshValues();
            return true;
        }

        void onStep(cocos2d::CCObject* sender) {
            const int tag = sender ? sender->getTag() : -1;
            const int index = tag / 2;
            if (tag < 0 || index >= kParamCount) return;

            const auto param = static_cast<Param>(index);
            auto* value = paramValue(param);
            if (!value) return;

            const bool increase = tag % 2 == 1;
            *value += increase ? paramStep(param) : -paramStep(param);
            clampParam(param, *value);

            this->refreshValues();
            JLBadges::saveBadgeSettings();
            JLBadges::BadgeRow::refreshAll();
        }

        void refreshValues() {
            for (int i = 0; i < kParamCount; i++) {
                auto* label = m_values[i];
                const auto* value = paramValue(static_cast<Param>(i));
                if (!label || !value) continue;
                label->setString(std::to_string(static_cast<int>(std::lround(*value))).c_str());
            }
        }

    private:
        std::array<cocos2d::CCLabelBMFont*, kParamCount> m_values {};
    };
}

$on_game(Loaded) {
    static bool installed = false;
    if (installed) return;
    installed = true;

    JLBadges::loadBadgeSettings();

    auto* overlay = OverlayManager::get();
    if (!overlay) return;
    if (overlay->getChildByID("jl-badge-debug")) return;

    auto* layer = BadgeDebugLayer::create();
    if (!layer) return;

    layer->setID("jl-badge-debug");
    overlay->addChild(layer, 9999);
}
