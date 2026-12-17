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
        text->setScale(0.3f);

        const float width = text->getContentWidth() * text->getScale() + 10.f;
        const float height = text->getContentHeight() * text->getScale() + 4.f;

        auto* holder = CCNode::create();
        holder->setID(kEarlyBadgeID);
        holder->setContentSize({width, height});
        holder->setPosition({box.getMaxX() + width * 0.5f + 4.f, box.getMidY()});

        auto* bg = NineSlice::create("square02b_001.png");
        if (bg) {
            bg->setColor({140, 80, 210});
            bg->setOpacity(235);
            bg->setContentSize({width, height});
            bg->setAnchorPoint({0.5f, 0.5f});
            holder->addChild(bg, -1);
        }

        text->setAnchorPoint({0.5f, 0.5f});
        text->setPosition({0.f, 1.f});
        holder->addChild(text);

        parent->addChild(holder, 50);
    }
};
