#include <Geode/Geode.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

#include "EarlyTagLayout.hpp"

using namespace geode::prelude;

namespace {
    enum Param {
        kSizeX,
        kSizeY,
        kPosX,
        kPosY,
        kParamCount,
    };

    char const* paramName(Param param) {
        switch (param) {
            case kSizeX: return "SizeX";
            case kSizeY: return "SizeY";
            case kPosX: return "PosX";
            case kPosY: return "PosY";
            default: return "";
        }
    }

    float* paramValue(Param param) {
        auto& layout = JLEarly::tagLayout();
        switch (param) {
            case kSizeX: return &layout.sizeX;
            case kSizeY: return &layout.sizeY;
            case kPosX: return &layout.posX;
            case kPosY: return &layout.posY;
            default: return nullptr;
        }
    }

    void clampParam(Param param, float& value) {
        switch (param) {
            case kSizeX:
            case kSizeY: value = std::clamp(value, 6.f, 400.f); break;
            case kPosX:
            case kPosY: value = std::clamp(value, -300.f, 300.f); break;
            default: break;
        }
    }

    std::string formatValue(float value) {
        return std::to_string(static_cast<int>(std::lround(value)));
    }

    // Always-on-top panel for tuning the Early tag against a real level cell:
    // plain number inputs, applied on Enter or when the field loses focus.
    class EarlyDebugLayer final : public cocos2d::CCLayer {
    public:
        static EarlyDebugLayer* create() {
            auto* layer = new EarlyDebugLayer();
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

            constexpr float panelW = 236.f;
            constexpr float rowH = 26.f;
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

            auto* title = CCLabelBMFont::create("Early tag", "bigFont.fnt");
            title->setScale(0.45f);
            title->setPosition({panelW * 0.5f, panelH - 12.f});
            panel->addChild(title);

            for (int i = 0; i < kParamCount; i++) {
                const auto param = static_cast<Param>(i);
                const float y = panelH - 36.f - rowH * i;

                auto* name = CCLabelBMFont::create(paramName(param), "chatFont.fnt");
                name->setAnchorPoint({0.f, 0.5f});
                name->setScale(0.55f);
                name->setPosition({8.f, y});
                panel->addChild(name);

                auto* input = geode::TextInput::create({70.f, 22.f}, "0", "bigFont.fnt");
                input->setFontScale(0.5f);
                input->setMaxCharCount(6);
                input->setCommonFilter(CommonFilter::Float);
                input->setAlignment(Label::Alignment::Right);
                input->setString(formatValue(*paramValue(param)), false);
                input->setPosition({panelW - 45.f, y});
                input->setEnterCallback([this, i](std::string const& value) {
                    this->commit(i, value);
                });
                input->setFocusCallback([this, i](geode::TextInput::FocusState state) {
                    if (state == geode::TextInput::FocusState::Unfocused) {
                        this->commit(i, m_inputs[i]->getString());
                    }
                });
                // Keep the panel above the on-screen keyboard on phones.
                input->setKeyboardOffsetCallback([this](float offset) {
                    this->setPosition({0.f, offset});
                });
                input->setKeyboardHideCallback([this] {
                    this->setPosition({0.f, 0.f});
                });
                panel->addChild(input);
                m_inputs[i] = input;
            }

            return true;
        }

    private:
        void commit(int index, std::string const& text) {
            const auto param = static_cast<Param>(index);
            auto* value = paramValue(param);
            if (!value) return;

            if (auto parsed = utils::numFromString<float>(text)) {
                float next = parsed.unwrap();
                clampParam(param, next);
                *value = next;
                JLEarly::saveTagLayout();
                JLEarly::refreshTags();
            }
            this->refreshValues();
        }

        void refreshValues() {
            for (int i = 0; i < kParamCount; i++) {
                auto* input = m_inputs[i];
                const auto* value = paramValue(static_cast<Param>(i));
                if (!input || !value) continue;
                input->setString(formatValue(*value), false);
            }
        }

        std::array<geode::TextInput*, kParamCount> m_inputs {};
    };
}

$on_game(Loaded) {
    auto* overlay = OverlayManager::get();
    if (!overlay) return;
    // The overlay is cleared when game textures unload, so re-add the panel then.
    if (overlay->getChildByID("jl-early-tag-debug")) return;

    auto* layer = EarlyDebugLayer::create();
    if (!layer) return;

    layer->setID("jl-early-tag-debug");
    overlay->addChild(layer, 9999);
}
