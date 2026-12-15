#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>
#include <Geode/Geode.hpp>

// Adapted from Jouca's Badges API (https://github.com/Jouca/BadgesAPI), trimmed down to
// the parts JustLand needs: showing badges next to a username with a name tooltip.

namespace JLBadges {
    struct BadgeDef final {
        std::string_view name;
        unsigned char const* imageData;
        std::size_t imageSize;
    };

    // All badges shipped with the mod.
    std::vector<BadgeDef const*> const& allBadges();

    // Badges to show for a user. This is currently a stable pseudo-random test
    // selection, so every account gets a few badges to check how they render.
    // TODO: replace with the badges returned by the JustLand GDPS for the account.
    std::vector<BadgeDef const*> badgesForUser(int accountID, std::string const& username);

    // Uniform on-screen size for every badge, per context.
    constexpr float kProfileBadgeSize = 30.0f;
    constexpr float kCommentBadgeSize = 20.0f;

    // Builds a badge sprite at its native size; the row scales all badges the same way.
    cocos2d::CCSprite* createBadgeSprite(BadgeDef const& def);

    inline constexpr char const* kBadgeRowID = "jl-badges-row";
    inline constexpr char const* kBadgeTooltipID = "jl-badge-tooltip";
}
