#include <Geode/Geode.hpp>
#include <Geode/modify/GameLevelManager.hpp>
#include <Geode/modify/LevelCell.hpp>
#include <Geode/ui/NineSlice.hpp>

#include "EarlyAccess.hpp"

using namespace geode::prelude;

namespace {
    constexpr char const* kEarlyBadgeID = "jl-early-level-badge";

    CCLabelBMFont* findLabelWithText(CCNode* root, std::string const& text) {
        if (!root || text.empty()) return nullptr;

        for (auto* child : CCArrayExt<CCNode*>(root->getChildren())) {
            if (!child) continue;

            if (auto* label = typeinfo_cast<CCLabelBMFont*>(child)) {
                if (auto const* value = label->getString(); value && text == value) return label;
            }

            if (auto* found = findLabelWithText(child, text)) return found;
        }
        return nullptr;
    }

    // Rounded rectangle for the badge background. The nine-slice frame differs
    // between GD versions, so try the known ones in order.
    NineSlice* createPill(float width, float height, cocos2d::ccColor3B color) {
        constexpr char const* kFrames[] = {
            "square02b_001.png",
            "square02_001.png",
            "GJ_square01.png",
        };

        for (auto const* frame : kFrames) {
            auto* slice = NineSlice::createWithSpriteFrameName(frame);
            if (!slice) continue;

            // Default insets are a third of the texture, which makes the corners
            // almost circular at this size; halving them keeps them tight.
            slice->setScaleMultiplier(0.5f);
            slice->setColor(color);
            slice->setContentSize({width, height});
            slice->setAnchorPoint({0.5f, 0.5f});
            return slice;
        }
        return nullptr;
    }
}

class $modify(JLListGameLevelManager, GameLevelManager) {
    // Lists are parsed here, so the early marker is read before the cells are
    // created; the server sends it only to viewers allowed to see the level.
    void onGetOnlineLevelsCompleted(std::string response, std::string tag) {
        JLEarly::scanLevelList(response);
        GameLevelManager::onGetOnlineLevelsCompleted(std::move(response), std::move(tag));
    }
};

class $modify(JLLevelCell, LevelCell) {
    void loadFromLevel(GJGameLevel* level) {
        LevelCell::loadFromLevel(level);

        if (auto* old = this->getChildByIDRecursive(kEarlyBadgeID)) old->removeFromParent();
        if (!level) return;
        if (!JLEarly::isEarly(static_cast<int>(level->m_levelID))) return;

        this->addEarlyBadge(level->m_levelName);
    }

    // Marks a level that is still inside its 24 hour early access window.
    void addEarlyBadge(std::string const& levelName) {
        auto* label = findLabelWithText(this, levelName);
        if (!label || !label->getParent()) return;

        auto* parent = label->getParent();
        auto const box = label->boundingBox();

        auto* text = CCLabelBMFont::create("Early", "bigFont.fnt");
        if (!text) return;
        text->setScale(0.35f);

        const float width = text->getContentWidth() * text->getScale() + 13.f;
        const float height = text->getContentHeight() * text->getScale() + 7.f;

        auto* holder = CCNode::create();
        holder->setID(kEarlyBadgeID);
        holder->setContentSize({width, height});
        holder->setPosition({box.getMaxX() + width * 0.5f + 4.f, box.getMidY()});

        // Geode index style: a light rim around a flat purple fill, small radius.
        if (auto* rim = createPill(width, height, {201, 165, 234})) holder->addChild(rim, -2);
        if (auto* fill = createPill(width - 3.f, height - 3.f, {150, 90, 199})) holder->addChild(fill, -1);

        text->setAnchorPoint({0.5f, 0.5f});
        text->setPosition({0.f, 0.5f});
        holder->addChild(text);

        parent->addChild(holder, 50);
    }
};
