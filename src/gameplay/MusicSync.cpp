#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include <algorithm>
#include <cstdlib>

using namespace geode::prelude;

namespace {
    constexpr char const* kMusicSync = "music-sync";
    constexpr char const* kMusicSyncMs = "music-sync-ms";

    // A PlayLayer cannot carry extra fields, so the bookkeeping lives here; GD only
    // ever has one PlayLayer alive at a time.
    float s_checkClock = 0.f;
    float s_grace = 0.f;
    double s_lastLevelTime = 0.0;
    int s_corrections = 0;
    bool s_warned = false;

    bool syncEnabled() {
        return Mod::get()->getSettingValue<bool>(kMusicSync);
    }

    unsigned int syncThreshold() {
        auto const value = Mod::get()->getSettingValue<int64_t>(kMusicSyncMs);
        return static_cast<unsigned int>(std::clamp<int64_t>(value, 30, 2000));
    }

    // GD keeps its music entries keyed by its own music id, so the level song is
    // found by file name instead of assuming a constant id.
    int findLevelMusicID(std::string const& fileName) {
        if (fileName.empty()) return -1;

        auto* engine = FMODAudioEngine::sharedEngine();
        if (!engine) return -1;

        for (auto const& [musicID, music] : engine->m_fmodMusic) {
            if (music.m_filePath.empty()) continue;
            if (music.m_filePath.find(fileName) != std::string::npos) return musicID;
        }
        return -1;
    }

    int musicChannelID(int musicID) {
        auto* engine = FMODAudioEngine::sharedEngine();
        if (!engine) return -1;

        auto it = engine->m_fmodMusic.find(musicID);
        if (it == engine->m_fmodMusic.end()) return -1;
        return it->second.m_channelID;
    }
}

class $modify(JLMusicSyncLayer, PlayLayer) {
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);

        if (!syncEnabled()) return;
        if (m_isPaused || m_isPracticeMode || !m_level) return;

        // A retry or a checkpoint resume restarts the song from its own position, so
        // leave it alone for a moment instead of fighting the engine.
        auto const levelTime = m_gameState.m_levelTime;
        if (levelTime + 0.05 < s_lastLevelTime) {
            s_grace = 1.f;
            s_corrections = 0;
        }
        s_lastLevelTime = levelTime;

        if (s_grace > 0.f) {
            s_grace = std::max(0.f, s_grace - dt);
            return;
        }

        // Four checks a second are plenty; the song drifts slowly.
        s_checkClock += dt;
        if (s_checkClock < 0.25f) return;
        s_checkClock = 0.f;

        if (levelTime <= 0.0) return; // the attempt has not started yet

        auto* engine = FMODAudioEngine::sharedEngine();
        if (!engine) return;

        auto const musicID = findLevelMusicID(m_level->getAudioFileName());
        if (musicID < 0) return;

        auto const channel = musicChannelID(musicID);
        if (channel < 0) return;

        auto const musicMs = engine->getMusicTimeMS(channel);
        if (musicMs == 0) return; // still fading in

        auto const levelMs = static_cast<unsigned int>(levelTime * 1000.0);
        auto const diff = static_cast<long long>(musicMs) - static_cast<long long>(levelMs);

        // A wild gap means the clock is not what the sync expects (start pos, a song
        // trigger, another audio mod), so leave the song alone instead of jumping it.
        if (std::llabs(diff) > 20000) return;
        if (static_cast<unsigned int>(std::llabs(diff)) <= syncThreshold()) return;

        log::info("music sync: {:.2f}s into the level, song {} ms, level {} ms, drift {} ms",
            levelTime, musicMs, levelMs, diff);

        engine->setMusicTimeMS(levelMs, true, musicID);
        s_grace = 1.f;

        if (++s_corrections == 10 && !s_warned) {
            s_warned = true;
            log::warn("music sync: the song keeps drifting; try a higher threshold or check for other audio mods");
        }
    }
};
