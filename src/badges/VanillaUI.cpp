#include "VanillaUI.hpp"

#include <vector>

using namespace geode::prelude;

namespace {
    // Mod badge sprites GD creates for moderator levels 1-3.
    constexpr char const* kVanillaBadgeFrames[] = {
        "modBadge_01_001.png",
        "modBadge_02_001.png",
        "modBadge_03_001.png",
    };

    constexpr char const* kStatInfoFrame = "GJ_infoIcon_001.png";
    constexpr float kStatInfoGap = 8.f;

    bool isVanillaBadge(cocos2d::CCNode* node) {
        for (auto const* frame : kVanillaBadgeFrames) {
            if (geode::cocos::isSpriteFrameName(node, frame)) return true;
        }
        return false;
    }

    void collectVanillaBadges(cocos2d::CCNode* node, std::vector<cocos2d::CCNode*>& out) {
        if (!node) return;

        for (auto* child : CCArrayExt<cocos2d::CCNode*>(node->getChildren())) {
            if (!child) continue;

            if (isVanillaBadge(child)) {
                // Stop here: the sprite inside the button has the same frame.
                out.push_back(child);
                continue;
            }

            collectVanillaBadges(child, out);
        }
    }

    cocos2d::CCNode* findSpriteFrame(cocos2d::CCNode* node, char const* frame) {
        if (!node) return nullptr;

        for (auto* child : CCArrayExt<cocos2d::CCNode*>(node->getChildren())) {
            if (!child) continue;

            if (geode::cocos::isSpriteFrameName(child, frame)) return child;
            if (auto* found = findSpriteFrame(child, frame)) return found;
        }
        return nullptr;
    }
}

namespace JLBadges {
    void hideVanillaBadges(cocos2d::CCNode* root) {
        if (!root) return;

        std::vector<cocos2d::CCNode*> found;
        collectVanillaBadges(root, found);

        for (auto* node : found) node->setVisible(false);
        if (!found.empty()) log::debug("badges: hid {} vanilla badge(s)", found.size());
    }

    void moveStatInfoButtonLeft(cocos2d::CCNode* root, cocos2d::CCLabelBMFont* usernameLabel) {
        if (!root || !usernameLabel) return;

        auto* labelParent = usernameLabel->getParent();
        if (!labelParent) return;

        auto* item = findSpriteFrame(root, kStatInfoFrame);
        if (!item) return;

        auto* itemParent = item->getParent();
        if (!itemParent) return;

        // Put the button just left of the nickname. The math is based on the label
        // only, so calling this repeatedly does not walk the button further away.
        auto const box = usernameLabel->boundingBox();
        auto const labelLeft = itemParent->convertToNodeSpace(labelParent->convertToWorldSpace({box.getMinX(), box.getMidY()}));
        auto const halfWidth = item->boundingBox().size.width * 0.5f;

        item->setPosition({labelLeft.x - halfWidth - kStatInfoGap, item->getPositionY()});
    }
}
