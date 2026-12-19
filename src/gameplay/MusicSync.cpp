#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <string>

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
    int s_diagTick = 0;
    bool s_warned = false;
    bool s_dumpedMusic = false;

    // Frame pacing probe for the diagnostic line.
    bool s_haveFrame = false;
    std::chrono::steady_clock::time_point s_lastFrame;
    int s_frameCount = 0;
    double s_gapSum = 0.0;
    double s_maxGap = 0.0;

    enum class PosSource { None, ChannelPosition, ByMusicID, ByChannel };

    char const* sourceName(PosSource source) {
        switch (source) {
            case PosSource::ChannelPosition: return "channel";
            case PosSource::ByMusicID: return "by-music-id";
            case PosSource::ByChannel: return "by-channel-id";
            default: return "none";
        }
    }

    unsigned int readSongMs(FMODAudioEngine* engine, int musicID, int channel, PosSource& source) {
        if (auto* ch = engine->channelForChannelID(channel)) {
            unsigned int pos = 0;
            if (ch->getPosition(&pos, FMOD_TIMEUNIT_MS) == FMOD_OK) {
                source = PosSource::ChannelPosition;
                return pos;
            }
        }
        if (auto pos = engine->getMusicTimeMS(musicID); pos > 0) {
            source = PosSource::ByMusicID;
            return pos;
        }
        if (auto pos = engine->getMusicTimeMS(channel); pos > 0) {
            source = PosSource::ByChannel;
            return pos;
        }
        source = PosSource::None;
        return 0;
    }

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

    void dumpMusicState(FMODAudioEngine* engine, int musicID, int channel, std::string const& file,
                        double stateTime, double attemptTime, double currentTime) {
        log::info("music sync: level file '{}', state={:.2f}s attempt={:.2f}s current={:.2f}s",
            file, stateTime, attemptTime, currentTime);
        for (auto const& [id, music] : engine->m_fmodMusic) {
            log::info("music sync: fmod music id={} channel={} path='{}'", id, music.m_channelID, music.m_filePath);
        }
        for (auto const& [id, ptr] : engine->m_channelIDToChannel) {
            log::info("music sync: channel map id={} ptr={}", id, static_cast<void*>(ptr));
        }
        for (int id = 0; id < 4; id++) {
            log::info("music sync: music id {} -> channel {}, playing={}", id,
                engine->getMusicChannelID(id), engine->isMusicPlaying(id));
        }

        if (auto* ch = engine->channelForChannelID(channel)) {
            unsigned int pos = 0;
            bool playing = false;
            bool paused = false;
            float pitch = 0.f;
            auto const res = ch->getPosition(&pos, FMOD_TIMEUNIT_MS);
            ch->isPlaying(&playing);
            ch->getPaused(&paused);
            ch->getPitch(&pitch);
            log::info("music sync: channel {} ptr={} getPosition={} ({} ms) playing={} paused={} pitch={:.3f}",
                channel, static_cast<void*>(ch), static_cast<int>(res), pos, playing, paused, pitch);
        } else {
            log::info("music sync: channel {} lookup returned null", channel);
        }
        log::info("music sync: time readouts: by-channel={} ms by-music-id={} ms",
            engine->getMusicTimeMS(channel), engine->getMusicTimeMS(musicID));
    }
}

$on_mod(Loaded) {
    log::info("music sync: setting={} threshold={} ms",
        Mod::get()->getSettingValue<bool>(kMusicSync),
        Mod::get()->getSettingValue<int64_t>(kMusicSyncMs));
}

class $modify(JLMusicSyncLayer, PlayLayer) {
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);

        if (!syncEnabled() || !m_level) {
            s_haveFrame = false;
            return;
        }

        // Frame pacing probe: wall time between gameplay frames, independent of dt.
        auto const frameNow = std::chrono::steady_clock::now();
        if (s_haveFrame) {
            double const gapMs = std::chrono::duration<double, std::milli>(frameNow - s_lastFrame).count();
            s_frameCount++;
            s_gapSum += gapMs;
            s_maxGap = std::max(s_maxGap, gapMs);
        }
        s_lastFrame = frameNow;
        s_haveFrame = true;

        if (m_isPaused || m_isPracticeMode) return;

        // GD 2.2 keeps the gameplay clock in the game state; fall back to the attempt
        // timer if the state is not being advanced for some reason.
        auto const stateTime = m_gameState.m_levelTime;
        auto const levelTime = stateTime > 0.0 ? stateTime : m_attemptTime;

        // A retry or a checkpoint resume restarts the song from its own position, so
        // leave it alone for a moment instead of fighting the engine.
        if (levelTime + 0.05 < s_lastLevelTime) {
            s_grace = 1.f;
            s_corrections = 0;
            s_dumpedMusic = false;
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

        auto* engine = FMODAudioEngine::sharedEngine();
        if (!engine) return;

        auto const file = m_level->getAudioFileName();
        auto const musicID = findLevelMusicID(file);
        auto const channel = musicID >= 0 ? musicChannelID(musicID) : -1;

        if (!s_dumpedMusic) {
            s_dumpedMusic = true;
            dumpMusicState(engine, musicID, channel, file, stateTime, m_attemptTime, m_currentTime);
        }

        PosSource source = PosSource::None;
        auto const musicMs = channel >= 0 ? readSongMs(engine, musicID, channel, source) : 0u;
        auto const levelMs = static_cast<unsigned int>(std::max(levelTime, 0.0) * 1000.0);
        auto const diff = static_cast<long long>(musicMs) - static_cast<long long>(levelMs);

        // Every 2 seconds, whether or not anything was corrected.
        if ((++s_diagTick % 8) == 0) {
            double const fps = s_frameCount > 0 ? s_frameCount * 1000.0 / std::max(s_gapSum, 1.0) : 0.0;
            double const avgGap = s_frameCount > 0 ? s_gapSum / s_frameCount : 0.0;
            log::info("music sync: lvl={:.2f}s song={} ms level={} ms diff={} ms id={} ch={} src={} fps={:.1f} avgGap={:.1f}ms maxGap={:.1f}ms",
                levelTime, musicMs, levelMs, diff, musicID, channel, sourceName(source), fps, avgGap, s_maxGap);
            s_frameCount = 0;
            s_gapSum = 0.0;
            s_maxGap = 0.0;
        }

        if (levelTime <= 0.0 || channel < 0 || musicMs == 0) return;

        // A wild gap means the clock is not what the sync expects (start pos, a song
        // trigger, another audio mod), so leave the song alone instead of jumping it.
        if (std::llabs(diff) > 20000) return;
        if (static_cast<unsigned int>(std::llabs(diff)) <= syncThreshold()) return;

        log::info("music sync: pulling song from {} ms to {} ms (level {:.2f}s)", musicMs, levelMs, levelTime);
        engine->setMusicTimeMS(levelMs, true, musicID);
        s_grace = 1.f;

        if (++s_corrections == 10 && !s_warned) {
            s_warned = true;
            log::warn("music sync: the song keeps drifting; the level clock runs at a different speed than the song");
        }
    }
};
