#pragma once

#include <Geode/Geode.hpp>

namespace JLBadges {
    // Badge layout, tunable in game through the debug panel and persisted to the mod's
    // save directory, so values survive restarts while the look is being adjusted.
    struct BadgeSettings final {
        float profileSize = 40.f;
        float commentSize = 26.f;
        float badgeGap = 1.f;
        float labelGap = 3.f;
        float offsetX = 0.f;
        float offsetY = 0.f;
    };

    BadgeSettings& badgeSettings();
    void loadBadgeSettings();
    void saveBadgeSettings();
}
