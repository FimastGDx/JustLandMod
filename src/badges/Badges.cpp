#include "Badges.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>

#include <Geode/utils/async.hpp>
#include <Geode/utils/general.hpp>
#include <Geode/utils/web.hpp>

#include "EmbeddedImage.hpp"
#include "IntroAssets.hpp"

using namespace geode::prelude;

namespace JLBadges {
    namespace {
        // Every badge image is normalized to the same 64x64 canvas, so the row can scale
        // them all by the same factor and they keep the same size in game.
        const std::array<BadgeDef, 11> kBadges {{
            {1, "Moderator", BADGE_MODERATOR_PNG, sizeof(BADGE_MODERATOR_PNG)},
            {2, "Elder Moderator", BADGE_ELDER_MODERATOR_PNG, sizeof(BADGE_ELDER_MODERATOR_PNG)},
            {3, "Leaderboard Mod", BADGE_LEADERBOARD_MOD_PNG, sizeof(BADGE_LEADERBOARD_MOD_PNG)},
            {4, "Owner", BADGE_OWNER_PNG, sizeof(BADGE_OWNER_PNG)},
            {5, "Developer", BADGE_DEV_PNG, sizeof(BADGE_DEV_PNG)},
            {6, "YouTuber", BADGE_YT_PNG, sizeof(BADGE_YT_PNG)},
            {7, "Verified", BADGE_VERIFIED_PNG, sizeof(BADGE_VERIFIED_PNG)},
            {8, "Level Rush", BADGE_LEVEL_RUSH_PNG, sizeof(BADGE_LEVEL_RUSH_PNG)},
            {9, "Creator", BADGE_CREATOR_PNG, sizeof(BADGE_CREATOR_PNG)},
            {10, "Early Access", BADGE_EARLY_ACCESS_PNG, sizeof(BADGE_EARLY_ACCESS_PNG)},
            {11, "Supporter", BADGE_SUPPORTER_PNG, sizeof(BADGE_SUPPORTER_PNG)},
        }};

        constexpr char const* kBadgesURL = "https://gdps.justland.fun/database/getBadges";
        constexpr auto kCacheTTL = std::chrono::seconds(120);

        using Clock = std::chrono::steady_clock;

        struct CacheEntry final {
            BadgeList badges;
            Clock::time_point fetchedAt;
        };

        // Leaked on purpose: badge rows may outlive static deinitialization.
        std::unordered_map<std::string, CacheEntry>& cache() {
            static auto* map = new std::unordered_map<std::string, CacheEntry>();
            return *map;
        }

        std::unordered_map<std::string, std::vector<BadgeCallback>>& pending() {
            static auto* map = new std::unordered_map<std::string, std::vector<BadgeCallback>>();
            return *map;
        }

        // Form-encodes the username for the request body.
        std::string urlEncode(std::string const& value) {
            constexpr char const* hex = "0123456789ABCDEF";
            std::string out;
            out.reserve(value.size() * 3);
            for (unsigned char c : value) {
                if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
                    out.push_back(static_cast<char>(c));
                } else if (c == ' ') {
                    out.push_back('+');
                } else {
                    out.push_back('%');
                    out.push_back(hex[c >> 4]);
                    out.push_back(hex[c & 0xF]);
                }
            }
            return out;
        }

        BadgeList parseBadges(std::string const& body) {
            std::string_view view = body;
            while (!view.empty() && std::isspace(static_cast<unsigned char>(view.front()))) {
                view.remove_prefix(1);
            }
            while (!view.empty() && std::isspace(static_cast<unsigned char>(view.back()))) {
                view.remove_suffix(1);
            }

            if (view.empty()) return {};
            if (view == "0") return {};
            if (view == "-1") {
                log::warn("badges: server reported an error for the request");
                return {};
            }

            BadgeList out;
            std::size_t start = 0;
            while (start <= view.size()) {
                const auto colon = view.find(':', start);
                const auto end = colon == std::string_view::npos ? view.size() : colon;
                const auto part = view.substr(start, end - start);

                int id = 0;
                const auto result = std::from_chars(part.data(), part.data() + part.size(), id);
                if (!part.empty() && result.ec == std::errc{} && result.ptr == part.data() + part.size()) {
                    if (auto const* def = badgeById(id)) {
                        out.push_back(def);
                    } else {
                        log::warn("badges: server sent unknown badge id {}", id);
                    }
                }

                if (colon == std::string_view::npos) break;
                start = colon + 1;
            }
            return out;
        }
    }

    BadgeList const& allBadges() {
        static BadgeList const badges = [] {
            BadgeList out;
            out.reserve(kBadges.size());
            for (auto const& def : kBadges) out.push_back(&def);
            return out;
        }();
        return badges;
    }

    BadgeDef const* badgeById(int id) {
        for (auto const& def : kBadges) {
            if (def.id == id) return &def;
        }
        return nullptr;
    }

    void fetchBadges(std::string const& username, BadgeCallback callback) {
        if (username.empty() || !callback) return;

        const auto now = Clock::now();
        if (auto it = cache().find(username); it != cache().end()) {
            if (now - it->second.fetchedAt < kCacheTTL) {
                // Copy, so a callback that changes the cache cannot invalidate it.
                const auto badges = it->second.badges;
                callback(badges);
                return;
            }
            cache().erase(it);
        }

        if (auto it = pending().find(username); it != pending().end()) {
            it->second.push_back(std::move(callback));
            return;
        }
        pending()[username].push_back(std::move(callback));

        web::WebRequest request;
        request.header("Content-Type", "application/x-www-form-urlencoded");
        request.bodyString("userName=" + urlEncode(username));

        geode::async::spawn(request.post(kBadgesURL), [username](web::WebResponse response) {
            BadgeList badges;
            if (response.ok()) {
                badges = parseBadges(response.string().unwrapOr(""));
                log::debug("badges: {} badges for {}", badges.size(), username);
            } else {
                log::warn("badges: request for {} failed ({})", username, response.code());
            }

            cache()[username] = {badges, Clock::now()};

            std::vector<BadgeCallback> callbacks;
            if (auto it = pending().find(username); it != pending().end()) {
                callbacks = std::move(it->second);
                pending().erase(it);
            }
            for (auto& cb : callbacks) {
                if (cb) cb(badges);
            }
        });
    }

    CCSprite* createBadgeSprite(BadgeDef const& def) {
        // Badge rows are rebuilt for every profile page and comment cell, so decode each
        // image once and share the texture between all sprites of that badge.
        static std::unordered_map<int, CCTexture2D*> textures;

        if (auto it = textures.find(def.id); it != textures.end()) {
            return CCSprite::createWithTexture(it->second);
        }

        auto* sprite = makeEmbeddedSprite(def.imageData, def.imageSize);
        if (!sprite) return nullptr;

        if (auto* texture = sprite->getTexture()) {
            texture->retain(); // the cache owns the texture for the lifetime of the process
            textures.emplace(def.id, texture);
        }
        return sprite;
    }
}
