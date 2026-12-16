#include "BadgeSettings.hpp"

#include <Geode/utils/file.hpp>
#include <sstream>
#include <vector>

using namespace geode::prelude;

namespace JLBadges {
    namespace {
        BadgeSettings s_settings;

        asp::fs::Path settingsPath() {
            return Mod::get()->getSaveDir() / "badge_layout.txt";
        }

        void ensureLoaded() {
            static bool loaded = false;
            if (loaded) return;
            loaded = true;
            loadBadgeSettings();
        }
    }

    BadgeSettings& badgeSettings() {
        ensureLoaded();
        return s_settings;
    }

    void loadBadgeSettings() {
        const auto data = file::readString(settingsPath()).unwrapOr("");
        if (data.empty()) return;

        std::istringstream in(data);
        std::vector<float> values;
        for (float value = 0.f; in >> value && values.size() < 6;) values.push_back(value);
        if (values.empty()) {
            log::warn("badges: could not parse layout '{}'", data);
            return;
        }

        BadgeSettings loaded;
        if (values.size() >= 6) {
            loaded.profileSize = values[0];
            loaded.commentSize = values[1];
            loaded.badgeGap = values[2];
            loaded.labelGap = values[3];
            loaded.offsetX = values[4];
            loaded.offsetY = values[5];
        } else {
            // Older layout: profile, comment, spacing, offsetX, offsetY.
            if (values.size() != 5) {
                log::warn("badges: could not parse layout '{}'", data);
                return;
            }
            loaded.profileSize = values[0];
            loaded.commentSize = values[1];
            loaded.badgeGap = values[2];
            loaded.labelGap = values[2];
            loaded.offsetX = values[3];
            loaded.offsetY = values[4];
        }

        s_settings = loaded;
        log::info("badges: layout {}", data);
    }

    void saveBadgeSettings() {
        const auto& s = s_settings;

        std::ostringstream out;
        out << s.profileSize << ' ' << s.commentSize << ' ' << s.badgeGap << ' '
            << s.labelGap << ' ' << s.offsetX << ' ' << s.offsetY << '\n';

        const auto dir = Mod::get()->getSaveDir();
        const auto path = dir / "badge_layout.txt";

        (void)file::createDirectoryAll(dir);
        if (!file::writeString(path, out.str())) {
            log::warn("badges: could not write layout to {}", path.string());
        }
    }
}
