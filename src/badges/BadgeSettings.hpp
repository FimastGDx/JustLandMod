#pragma once

#include <Geode/Geode.hpp>

namespace JLBadges {
    // Badge layout. These are the values that looked right in game; a
    // badge_layout.txt in the mod's save directory still overrides them, so an
    // old tuning file keeps working.
    struct BadgeSettings final {
        float profileSize = 42.f;
        float commentSize = 34.f;
        float badgeGap = -15.f;
        float labelGap = -5.f;
        float offsetX = 1.f;
        float offsetY = 0.f;
    };

    BadgeSettings& badgeSettings();
    void loadBadgeSettings();
}
