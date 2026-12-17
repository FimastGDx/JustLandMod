#include "EarlyAccess.hpp"

#include <algorithm>
#include <cctype>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <Geode/utils/async.hpp>
#include <Geode/utils/general.hpp>
#include <Geode/utils/web.hpp>

using namespace geode::prelude;

namespace {
    constexpr char const* kRolesURL = "https://gdps.justland.fun/database/getRoles";
    constexpr auto kRolesTTL = std::chrono::seconds(300);
    constexpr char const* kEarlyRole = "early access";

    using Clock = std::chrono::steady_clock;

    struct RolesEntry final {
        bool earlyAccess = false;
        Clock::time_point fetchedAt;
    };

    // Leaked on purpose: upload screens can outlive static deinitialization.
    std::unordered_map<std::string, RolesEntry>& rolesCache() {
        static auto* map = new std::unordered_map<std::string, RolesEntry>();
        return *map;
    }

    std::unordered_map<std::string, std::vector<std::function<void(JLEarly::RoleCheck)>>>& rolesPending() {
        static auto* map = new std::unordered_map<std::string, std::vector<std::function<void(JLEarly::RoleCheck)>>>();
        return *map;
    }

    std::unordered_map<int, long long>& earlyLevels() {
        static auto* map = new std::unordered_map<int, long long>();
        return *map;
    }

    bool pendingEarlyUpload = false;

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

    std::string toLower(std::string text) {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        return text;
    }

    // The GDPS returns the role names colon-separated, trimmed.
    bool hasEarlyAccessRole(std::string_view body) {
        std::size_t start = 0;
        while (start <= body.size()) {
            const auto colon = body.find(':', start);
            const auto end = colon == std::string_view::npos ? body.size() : colon;
            auto role = body.substr(start, end - start);

            while (!role.empty() && std::isspace(static_cast<unsigned char>(role.front()))) role.remove_prefix(1);
            while (!role.empty() && std::isspace(static_cast<unsigned char>(role.back()))) role.remove_suffix(1);

            if (toLower(std::string(role)) == kEarlyRole) return true;

            if (colon == std::string_view::npos) break;
            start = colon + 1;
        }
        return false;
    }
}

namespace JLEarly {
    void markEarly(int levelID, long long expiresAt) {
        if (levelID <= 0) return;
        if (expiresAt <= static_cast<long long>(std::time(nullptr))) {
            earlyLevels().erase(levelID);
            return;
        }
        earlyLevels()[levelID] = expiresAt;
    }

    bool isEarly(int levelID) {
        const auto it = earlyLevels().find(levelID);
        if (it == earlyLevels().end()) return false;
        return it->second > static_cast<long long>(std::time(nullptr));
    }

    namespace {
        // The GDPS puts "1:<levelID>:2:<name>" first in every level chunk, after
        // any custom segments, so the id is the first "1:<digits>:2:" pair.
        bool readLevelID(std::string const& text, std::size_t begin, std::size_t end, int& levelID) {
            auto pos = begin;
            while ((pos = text.find("1:", pos)) != std::string::npos && pos < end) {
                auto digits = pos + 2;
                auto digitsEnd = digits;
                while (digitsEnd < end && std::isdigit(static_cast<unsigned char>(text[digitsEnd]))) ++digitsEnd;

                if (digitsEnd > digits && digitsEnd + 3 <= end && text.compare(digitsEnd, 3, ":2:") == 0) {
                    levelID = std::atoi(text.substr(digits, digitsEnd - digits).c_str());
                    return levelID > 0;
                }
                pos = digits;
            }
            return false;
        }
    }

    void scanLevelList(std::string const& response) {
        // Levels are separated by '|'; each chunk may carry "jlEarly:<expiry>:"
        // right before the standard level fields.
        std::size_t pos = 0;
        while (pos < response.size()) {
            auto next = response.find('|', pos);
            auto end = next == std::string::npos ? response.size() : next;
            auto chunk = response.substr(pos, end - pos);
            pos = end + 1;

            auto marker = chunk.find("jlEarly:");
            if (marker == std::string::npos) continue;

            auto digits = marker + 8;
            auto digitsEnd = digits;
            while (digitsEnd < chunk.size() && std::isdigit(static_cast<unsigned char>(chunk[digitsEnd]))) ++digitsEnd;
            if (digitsEnd == digits) continue;

            int levelID = 0;
            if (!readLevelID(chunk, 0, chunk.size(), levelID)) continue;

            markEarly(levelID, std::strtoll(chunk.c_str() + digits, nullptr, 10));
        }
    }

    void requestRoleCheck(std::string const& username, std::function<void(RoleCheck)> callback) {
        if (username.empty() || !callback) {
            if (callback) callback(RoleCheck::Failed);
            return;
        }

        const auto now = Clock::now();
        if (auto it = rolesCache().find(username); it != rolesCache().end()) {
            if (now - it->second.fetchedAt < kRolesTTL) {
                const bool granted = it->second.earlyAccess;
                callback(granted ? RoleCheck::Granted : RoleCheck::Denied);
                return;
            }
            rolesCache().erase(it);
        }

        if (auto it = rolesPending().find(username); it != rolesPending().end()) {
            it->second.push_back(std::move(callback));
            return;
        }
        rolesPending()[username].push_back(std::move(callback));

        web::WebRequest request;
        request.header("Content-Type", "application/x-www-form-urlencoded");
        request.bodyString("userName=" + urlEncode(username));

        geode::async::spawn(request.post(kRolesURL), [username](web::WebResponse response) {
            RoleCheck result = RoleCheck::Failed;
            if (response.ok()) {
                const auto body = response.string().unwrapOr("");
                const bool granted = hasEarlyAccessRole(body);
                rolesCache()[username] = {granted, Clock::now()};
                result = granted ? RoleCheck::Granted : RoleCheck::Denied;
                log::debug("early: roles for {} are '{}'", username, body);
            } else {
                log::warn("early: roles request for {} failed ({})", username, response.code());
            }

            std::vector<std::function<void(RoleCheck)>> callbacks;
            if (auto it = rolesPending().find(username); it != rolesPending().end()) {
                callbacks = std::move(it->second);
                rolesPending().erase(it);
            }
            for (auto& cb : callbacks) {
                if (cb) cb(result);
            }
        });
    }

    void setPendingEarlyUpload(bool pending) {
        pendingEarlyUpload = pending;
    }

    bool consumePendingEarlyUpload() {
        const bool value = pendingEarlyUpload;
        pendingEarlyUpload = false;
        return value;
    }
}
