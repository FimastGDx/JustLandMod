#pragma once

#include <Geode/Geode.hpp>

namespace JLBadges {
    // GD draws its own moderator badge on profiles and comment cells. The badge
    // list comes from the GDPS, so those vanilla icons are hidden to avoid two
    // badges in the same place.
    void hideVanillaBadges(cocos2d::CCNode* root);

    // The profile page puts the "i" (stat info) button right next to the
    // nickname, where the custom badge row starts. Mirror it to the left side.
    void moveStatInfoButtonLeft(cocos2d::CCNode* root, cocos2d::CCLabelBMFont* usernameLabel);
}
