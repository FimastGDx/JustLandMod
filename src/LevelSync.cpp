#include "LevelSync.hpp"

#include <Geode/utils/async.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/utils/web.hpp>
#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <system_error>
#include <thread>

using namespace geode::prelude;

namespace {
    void removePath(asp::fs::Path const& path) {
        std::error_code ec;
        std::filesystem::remove(path.string(), ec);
    }

    constexpr auto INDEX_URL = "https://cdn.justland.fun/geode/justlandmod/levels/indexCode.txt";
    constexpr auto PACKAGE_BASE_URL = "https://cdn.justland.fun/geode/justlandmod/levels/";
    constexpr auto SAVED_INDEX_KEY = "levels-index";

    // folders owned by the package; they are replaced completely on every install
    constexpr std::array<const char*, 3> PACKAGE_DIRS = { "levels", "songs", "sfx" };

    geode::async::TaskHolder<web::WebResponse> s_requests;

    // runs once the levels are ready (installed or already up to date); not called on failure
    std::function<void()> s_onReady;

    void finishSync() {
        if (!s_onReady) return;
        auto callback = s_onReady;
        s_onReady = nullptr;
        callback();
    }

    // progress modal (not closable while it is open)
    MDPopup* s_popup = nullptr;
    CCLayerColor* s_fill = nullptr;
    CCLabelBMFont* s_percent = nullptr;

    std::string trimmed(std::string s) {
        auto isSpace = [](unsigned char c) { return std::isspace(c) != 0; };
        s.erase(s.begin(), std::find_if_not(s.begin(), s.end(), isSpace));
        s.erase(std::find_if_not(s.rbegin(), s.rend(), isSpace).base(), s.end());
        return s;
    }

    bool isDigits(std::string const& s) {
        return !s.empty() && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
    }

    std::string cachedIndex() {
        return Mod::get()->getSavedValue<std::string>(SAVED_INDEX_KEY, "");
    }

    void setCachedIndex(std::string const& index) {
        Mod::get()->setSavedValue<std::string>(SAVED_INDEX_KEY, index);
    }

    // removes a directory tree: files and subfolders first (longest paths first), then the directory itself
    void removeTree(asp::fs::Path const& dir) {
        auto entries = file::readDirectory(dir, true);
        if (entries.isOk()) {
            auto list = entries.unwrap();
            std::sort(list.begin(), list.end(), [](auto const& a, auto const& b) {
                return a.string().size() > b.string().size();
            });
            for (auto const& entry : list) {
                (void)removePath(entry);
            }
        }
        (void)removePath(dir);
    }

    void removePackageFolders() {
        auto base = Mod::get()->getConfigDir();
        for (auto dir : PACKAGE_DIRS) {
            removeTree(base / dir);
        }
    }

    void closeProgressModal() {
        if (s_popup) {
            s_popup->removeFromParentAndCleanup(true);
        }
        s_popup = nullptr;
        s_fill = nullptr;
        s_percent = nullptr;
    }

    void setProgress(float percent) {
        if (!s_fill || !s_percent) return;
        s_fill->setContentSize(CCSize(300.f * percent / 100.f, 14.f));
        s_percent->setString(fmt::format("{}%", static_cast<int>(percent)).c_str());
    }

    void showProgressModal(std::string title, std::string text) {
        closeProgressModal();

        auto popup = MDPopup::create(title, text, "OK");
        popup->m_buttonMenu->setVisible(false); // no buttons: the modal can't be closed
        popup->setKeypadEnabled(false);

        auto size = popup->getContentSize();

        auto bar = CCLayerColor::create(ccc4(40, 40, 40, 255), 300.f, 14.f);
        bar->setPosition({ size.width / 2 - 150.f, size.height / 2 - 60.f });
        popup->addChild(bar, 10);

        s_fill = CCLayerColor::create(ccc4(255, 140, 0, 255), 0.f, 14.f);
        s_fill->setPosition(bar->getPosition());
        popup->addChild(s_fill, 11);

        s_percent = CCLabelBMFont::create("0%", "bigFont.fnt");
        s_percent->setScale(0.5f);
        s_percent->setPosition({ size.width / 2, size.height / 2 - 90.f });
        popup->addChild(s_percent, 12);

        s_popup = popup;
        popup->show();
    }

    // shows the error and removes any half-written data, so the next launch downloads again
    void failSync(std::string message) {
        closeProgressModal();
        removePackageFolders();
        setCachedIndex("");
        FLAlertLayer::create("Main levels", message, "OK")->show();
    }

    void installPackage(std::string index, asp::fs::Path zipPath) {
        auto base = Mod::get()->getConfigDir();

        std::thread([index, zipPath, base] {
            // until the install succeeds, the cached index stays empty
            queueInMainThread([] { setCachedIndex(""); });
            for (auto dir : PACKAGE_DIRS) {
                removeTree(base / dir);
            }

            auto result = file::Unzip::intoDir(
                [](uint32_t current, uint32_t total) {
                    float percent = total > 0 ? static_cast<float>(current) * 100.f / total : 0.f;
                    queueInMainThread([percent] { setProgress(percent); });
                },
                zipPath,
                base,
                true
            );

            if (result.isErr()) {
                auto error = result.unwrapErr();
                queueInMainThread([error] {
                    failSync(fmt::format("Could not install main levels:\n{}", error));
                });
                return;
            }

            queueInMainThread([index] {
                setCachedIndex(index);
                closeProgressModal();
                Notification::create("Main levels are up to date", NotificationIcon::Success)->show();
                finishSync();
            });
        }).detach();
    }

    void downloadPackage(std::string index, bool updating) {
        auto zipPath = Mod::get()->getTempDir() / "levels-download.zip";
        (void)removePath(zipPath);

        showProgressModal(
            updating ? "Updating main levels" : "Downloading main levels",
            "Please wait, the game will open once the levels are ready."
        );

        auto progress = [](web::WebProgress const& p) {
            float percent = p.downloadProgress().value_or(0.f);
            queueInMainThread([percent] { setProgress(percent); });
        };

        s_requests.spawn(
            "JustLand levels package",
            web::WebRequest().onProgress(progress).get(fmt::format("{}{}.zip", PACKAGE_BASE_URL, index)),
            [index, zipPath](web::WebResponse response) {
                if (!response.ok()) {
                    failSync(fmt::format(
                        "Could not download main levels (HTTP {}).\nCheck your internet connection and restart the game.",
                        response.code()
                    ));
                    return;
                }

                auto written = response.into(zipPath);
                if (written.isErr()) {
                    (void)removePath(zipPath);
                    failSync("Could not save the main levels download.");
                    return;
                }

                installPackage(index, zipPath);
            }
        );
    }

    void checkIndex() {
        s_requests.spawn(
            "JustLand levels index",
            web::WebRequest().get(INDEX_URL),
            [](web::WebResponse response) {
                auto cached = cachedIndex();

                if (!response.ok()) {
                    // offline with levels already installed: keep playing with them
                    if (cached.empty()) {
                        failSync("Could not reach the main levels server.\nCheck your internet connection and restart the game.");
                    }
                    else {
                        finishSync();
                    }
                    return;
                }

                auto index = trimmed(response.string().unwrapOr(""));
                if (!isDigits(index)) {
                    if (cached.empty()) {
                        failSync("The main levels server returned an invalid index.");
                    }
                    else {
                        finishSync();
                    }
                    return;
                }

                if (index == cached) {
                    finishSync(); // already up to date
                    return;
                }

                downloadPackage(index, !cached.empty());
            }
        );
    }
}

namespace LevelSync {
    bool packageInstalled() {
        return !cachedIndex().empty();
    }

    void clearIndex() {
        setCachedIndex("");
    }

    void startSync(std::function<void()> onReady) {
        s_onReady = std::move(onReady);
        // leftover from an interrupted download
        (void)removePath(Mod::get()->getTempDir() / "levels-download.zip");
        checkIndex();
    }
}
