#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <vector>
#include <Geode/Geode.hpp>

// Adapted from Jouca's Badges API (https://github.com/Jouca/BadgesAPI), trimmed down to
// the parts JustLand needs: showing badges next to a username with a name tooltip.

namespace JLBadges {
    struct BadgeDef final {
        int id;
        std::string_view name;
        unsigned char const* imageData;
        std::size_t imageSize;
    };

    using BadgeList = std::vector<BadgeDef const*>;
    using BadgeCallback = std::function<void(BadgeList const&)>;

    // Badges shipped with the mod. Ids 1-3 are the global moderation badges,
    // ids 4 and up are the custom badges of this GDPS.
    BadgeList const& allBadges();
    BadgeDef const* badgeById(int id);

    // Builds a badge sprite at its native size; the row scales all badges the same way.
    cocos2d::CCSprite* createBadgeSprite(BadgeDef const& def);

    // Asks the GDPS which badges the account has. The server gets a POST with
    // `userName` and answers with a plain list of ids like `4:7:9`; `0` means no
    // badges, `-1` means the server could not answer. Results are cached per user
    // and the callback always runs on the main thread.
    void fetchBadges(std::string const& username, BadgeCallback callback);

    inline constexpr char const* kBadgeRowID = "jl-badges-row";
    inline constexpr char const* kBadgeTooltipID = "jl-badge-tooltip";
}
