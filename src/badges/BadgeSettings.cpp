#include "BadgeSettings.hpp"

#include <Geode/utils/file.hpp>
#include <sstream>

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
        BadgeSettings loaded;
        if (in >> loaded.profileSize >> loaded.commentSize >> loaded.spacing
               >> loaded.offsetX >> loaded.offsetY) {
            s_settings = loaded;
            log::info("badges: layout {}", data);
        } else {
            log::warn("badges: could not parse layout '{}'", data);
        }
    }

    void saveBadgeSettings() {
        const auto& s = s_settings;

        std::ostringstream out;
        out << s.profileSize << ' ' << s.commentSize << ' ' << s.spacing << ' '
            << s.offsetX << ' ' << s.offsetY << '\n';

        const auto dir = Mod::get()->getSaveDir();
        const auto path = dir / "badge_layout.txt";

        (void)file::createDirectoryAll(dir);
        if (!file::writeString(path, out.str())) {
            log::warn("badges: could not write layout to {}", path.string());
        }
    }
}
