#include <Geode/Geode.hpp>
#include <Geode/modify/GameLevelManager.hpp>
#include <Geode/modify/LevelCell.hpp>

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
    bool addEarlyBadge(std::string const& levelName) {
        auto* label = findLabelWithText(this, levelName);
        if (!label || !label->getParent()) return false;

        auto* parent = label->getParent();
        auto const box = label->boundingBox();

        // Geode index style tag: a flat tinted background with plain white text.
        // GD's own button art gives the rounded shape and padding for free.
        auto* pill = ButtonSprite::create("Early", 0, false, "bigFont.fnt", "GJ_button_01.png", 0.f, 0.4f);
        if (!pill) return false;

        pill->setID(kEarlyBadgeID);
        if (pill->m_BGSprite) pill->m_BGSprite->setColor({140, 82, 190});
        if (pill->m_label) pill->m_label->setColor({255, 255, 255});
        pill->setAnchorPoint({0.5f, 0.5f});
        pill->setPosition({box.getMaxX() + pill->getContentWidth() * 0.5f + 4.f, box.getMidY()});

        parent->addChild(pill, 50);
        return true;
    }
};
