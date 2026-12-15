#include "Badges.hpp"

#include <array>
#include <cstdint>
#include <unordered_map>

#include "EmbeddedImage.hpp"
#include "IntroAssets.hpp"

using namespace geode::prelude;

namespace JLBadges {
    namespace {
        // Every badge image is normalized to the same 64x64 canvas, so the row can scale
        // them all by the same factor and they keep the same size in game.
        const std::array<BadgeDef, 8> kBadges {{
            {"Owner", BADGE_OWNER_PNG, sizeof(BADGE_OWNER_PNG)},
            {"Developer", BADGE_DEV_PNG, sizeof(BADGE_DEV_PNG)},
            {"YouTuber", BADGE_YT_PNG, sizeof(BADGE_YT_PNG)},
            {"Verified", BADGE_VERIFIED_PNG, sizeof(BADGE_VERIFIED_PNG)},
            {"Level Rush", BADGE_LEVEL_RUSH_PNG, sizeof(BADGE_LEVEL_RUSH_PNG)},
            {"Creator", BADGE_CREATOR_PNG, sizeof(BADGE_CREATOR_PNG)},
            {"Early Access", BADGE_EARLY_ACCESS_PNG, sizeof(BADGE_EARLY_ACCESS_PNG)},
            {"Supporter", BADGE_SUPPORTER_PNG, sizeof(BADGE_SUPPORTER_PNG)},
        }};

        std::uint64_t hashUser(int accountID, std::string const& username) {
            // FNV-1a, stable across runs and platforms.
            std::uint64_t hash = 1469598103934665603ull;
            auto mix = [&hash](unsigned char byte) {
                hash ^= byte;
                hash *= 1099511628211ull;
            };
            for (char c : username) mix(static_cast<unsigned char>(c));
            mix(':');
            const auto id = static_cast<std::uint32_t>(accountID);
            for (int i = 0; i < 4; i++) mix(static_cast<unsigned char>((id >> (i * 8)) & 0xFF));
            return hash;
        }
    }

    std::vector<BadgeDef const*> const& allBadges() {
        static std::vector<BadgeDef const*> const badges = [] {
            std::vector<BadgeDef const*> out;
            out.reserve(kBadges.size());
            for (auto const& def : kBadges) out.push_back(&def);
            return out;
        }();
        return badges;
    }

    std::vector<BadgeDef const*> badgesForUser(int accountID, std::string const& username) {
        constexpr std::size_t count = 3;

        auto pool = allBadges();
        auto hash = hashUser(accountID, username);

        std::vector<BadgeDef const*> picked;
        picked.reserve(count);
        for (std::size_t i = 0; i < count && !pool.empty(); i++) {
            hash ^= hash >> 33;
            hash *= 0xff51afd7ed558ccdull;
            hash ^= hash >> 33;

            const auto index = static_cast<std::size_t>(hash % pool.size());
            picked.push_back(pool[index]);
            pool.erase(pool.begin() + index);
        }
        return picked;
    }

    CCSprite* createBadgeSprite(BadgeDef const& def) {
        // Badge rows are rebuilt for every profile page and comment cell, so decode each
        // image once and share the texture between all sprites of that badge.
        static std::unordered_map<std::string_view, CCTexture2D*> textures;

        if (auto it = textures.find(def.name); it != textures.end()) {
            return CCSprite::createWithTexture(it->second);
        }

        auto* sprite = makeEmbeddedSprite(def.imageData, def.imageSize);
        if (!sprite) return nullptr;

        if (auto* texture = sprite->getTexture()) {
            texture->retain(); // the cache owns the texture for the lifetime of the process
            textures.emplace(def.name, texture);
        }
        return sprite;
    }
}
