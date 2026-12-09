#pragma once
#include "raylib.h"
#include <array>
#include <cstdint>
#include <string>

namespace ga {

enum class MusicTrack : uint8_t {
    NONE = 0,
    MENU,
    BATTLE,
    BOSS,
    SHOP,
    WIN,
    LOSE,
    COUNT
};

class SoundEffects {
public:
    SoundEffects() = default;
    ~SoundEffects();

    SoundEffects(const SoundEffects&) = delete;
    SoundEffects& operator=(const SoundEffects&) = delete;

    void init();
    void loadMusicFromDir(const std::string& dir = "assets/sounds");
    void updateMusic(MusicTrack desired, float dt);

    void setMuted(bool muted);
    bool isMuted() const { return muted_; }

    void playPickup() const;
    void playPlace() const;
    void playCombo(int step) const;
    void playCoin() const;
    void playWin() const;

private:
    bool ready_ = false;
    bool muted_ = false;

    // Synthesized SFX
    Sound sfxPickup_{};
    Sound sfxPlace_{};
    Sound sfxCoin_{};
    Sound sfxWin_{};
    std::array<Sound, 6> sfxCombos_{};

    // Streamed Music Tracks
    static constexpr size_t TRACK_COUNT = static_cast<size_t>(MusicTrack::COUNT);
    std::array<Music, TRACK_COUNT> tracks_{};
    std::array<bool, TRACK_COUNT> trackLoaded_{};

    MusicTrack currentTrack_ = MusicTrack::NONE;
    MusicTrack pendingTrack_ = MusicTrack::NONE;
    bool fadingOut_ = false;
    float musicVolume_ = 0.0f;
    float targetVolume_ = 0.42f;
};

} // namespace ga