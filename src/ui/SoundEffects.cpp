#include "ui/SoundEffects.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace ga {

namespace {

Sound makeTone(float startFreq, float endFreq, float durationSec, float vol, bool squareMix = false) {
    const int sampleRate = 44100;
    unsigned int frames = static_cast<unsigned int>(sampleRate * durationSec);
    auto* data = static_cast<int16_t*>(RL_CALLOC(frames, sizeof(int16_t)));

    float phase = 0.0f;
    for (unsigned int i = 0; i < frames; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(frames);
        float freq = startFreq + (endFreq - startFreq) * t;
        phase += (2.0f * PI * freq) / static_cast<float>(sampleRate);

        float env = (1.0f - t) * (1.0f - t);
        if (i < 120) env *= (static_cast<float>(i) / 120.0f);

        float s = std::sin(phase);
        if (squareMix) {
            s = 0.65f * s + 0.35f * (s >= 0.0f ? 1.0f : -1.0f);
        }
        data[i] = static_cast<int16_t>(s * env * vol * 32760.0f);
    }

    Wave w{};
    w.frameCount = frames;
    w.sampleRate = sampleRate;
    w.sampleSize = 16;
    w.channels = 1;
    w.data = data;

    Sound snd = LoadSoundFromWave(w);
    UnloadWave(w);
    return snd;
}

Sound makeChordWin() {
    const int sampleRate = 44100;
    const float durationSec = 0.42f;
    unsigned int frames = static_cast<unsigned int>(sampleRate * durationSec);
    auto* data = static_cast<int16_t*>(RL_CALLOC(frames, sizeof(int16_t)));

    const float notes[4] = {523.25f, 659.25f, 783.99f, 1046.50f};
    for (unsigned int i = 0; i < frames; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(sampleRate);
        float mix = 0.0f;
        for (int n = 0; n < 4; ++n) {
            float onset = n * 0.06f;
            if (t >= onset) {
                float lt = (t - onset) / (durationSec - onset);
                float env = std::max(0.0f, 1.0f - lt);
                mix += std::sin(2.0f * PI * notes[n] * (t - onset)) * env * 0.25f;
            }
        }
        data[i] = static_cast<int16_t>(mix * 0.45f * 32760.0f);
    }

    Wave w{};
    w.frameCount = frames;
    w.sampleRate = sampleRate;
    w.sampleSize = 16;
    w.channels = 1;
    w.data = data;

    Sound snd = LoadSoundFromWave(w);
    UnloadWave(w);
    return snd;
}

} // namespace

void SoundEffects::init() {
    InitAudioDevice();
    if (!IsAudioDeviceReady()) {
        ready_ = false;
        return;
    }

    sfxPickup_ = makeTone(240.0f, 410.0f, 0.055f, 0.22f);
    sfxPlace_  = makeTone(170.0f, 68.0f,  0.075f, 0.34f, true);
    sfxCoin_   = makeTone(987.77f, 1318.51f, 0.16f, 0.25f);
    sfxWin_    = makeChordWin();

    static constexpr float scale[6] = {440.0f, 493.88f, 554.37f, 659.25f, 739.99f, 880.0f};
    for (int i = 0; i < 6; ++i) {
        sfxCombos_[i] = makeTone(scale[i], scale[i] * 1.06f, 0.16f, 0.24f);
    }
    ready_ = true;
}

void SoundEffects::loadMusicFromDir(const std::string& dir) {
    if (!ready_) return;

    auto loadTrack = [&](MusicTrack tr, const char* filename, bool loop) {
        size_t idx = static_cast<size_t>(tr);
        std::string fullPath = dir + "/" + filename;
        if (FileExists(fullPath.c_str())) {
            Music m = LoadMusicStream(fullPath.c_str());
            if (m.stream.buffer != nullptr) {
                m.looping = loop;
                tracks_[idx] = m;
                trackLoaded_[idx] = true;
            }
        }
    };

    loadTrack(MusicTrack::MENU,   "menu.mp3",   true);
    loadTrack(MusicTrack::BATTLE, "battle.mp3", true);
    loadTrack(MusicTrack::BOSS,   "boss.mp3",   true);
    loadTrack(MusicTrack::SHOP,   "shop.mp3",   true);
    loadTrack(MusicTrack::WIN,    "win.ogg",    false);
    loadTrack(MusicTrack::LOSE,   "lose.ogg",   false);
}

void SoundEffects::setMuted(bool muted) {
    muted_ = muted;
    if (ready_ && currentTrack_ != MusicTrack::NONE) {
        size_t idx = static_cast<size_t>(currentTrack_);
        if (trackLoaded_[idx]) {
            SetMusicVolume(tracks_[idx], muted_ ? 0.0f : musicVolume_);
        }
    }
}

void SoundEffects::updateMusic(MusicTrack desired, float dt) {
    if (!ready_) return;

    auto startTrack = [&](MusicTrack tr) {
        currentTrack_ = tr;
        if (tr == MusicTrack::NONE) return;
        size_t idx = static_cast<size_t>(tr);
        if (trackLoaded_[idx]) {
            StopMusicStream(tracks_[idx]);
            SeekMusicStream(tracks_[idx], 0.0f);
            PlayMusicStream(tracks_[idx]);
        }
    };

    auto stopCurrent = [&]() {
        if (currentTrack_ == MusicTrack::NONE) return;
        size_t idx = static_cast<size_t>(currentTrack_);
        if (trackLoaded_[idx]) {
            StopMusicStream(tracks_[idx]);
        }
        currentTrack_ = MusicTrack::NONE;
    };

    if (desired != currentTrack_ && desired != pendingTrack_) {
        if (currentTrack_ == MusicTrack::NONE ||
            desired == MusicTrack::WIN ||
            desired == MusicTrack::LOSE) {
            // Instant cue for first track or Win/Lose stings
            stopCurrent();
            pendingTrack_ = MusicTrack::NONE;
            fadingOut_ = false;
            musicVolume_ = targetVolume_;
            startTrack(desired);
        } else {
            pendingTrack_ = desired;
            fadingOut_ = true;
        }
    }

    if (fadingOut_) {
        musicVolume_ = std::max(0.0f, musicVolume_ - dt * 1.5f);
        if (musicVolume_ <= 0.001f) {
            stopCurrent();
            fadingOut_ = false;
            MusicTrack next = pendingTrack_;
            pendingTrack_ = MusicTrack::NONE;
            startTrack(next);
        }
    } else if (currentTrack_ != MusicTrack::NONE) {
        musicVolume_ = std::min(targetVolume_, musicVolume_ + dt * 1.2f);
    }

    if (currentTrack_ != MusicTrack::NONE) {
        size_t idx = static_cast<size_t>(currentTrack_);
        if (trackLoaded_[idx]) {
            SetMusicVolume(tracks_[idx], muted_ ? 0.0f : musicVolume_);
            UpdateMusicStream(tracks_[idx]);
        }
    }
}

SoundEffects::~SoundEffects() {
    if (!ready_) return;

    for (size_t i = 0; i < TRACK_COUNT; ++i) {
        if (trackLoaded_[i]) {
            StopMusicStream(tracks_[i]);
            UnloadMusicStream(tracks_[i]);
            trackLoaded_[i] = false;
        }
    }

    UnloadSound(sfxPickup_);
    UnloadSound(sfxPlace_);
    UnloadSound(sfxCoin_);
    UnloadSound(sfxWin_);
    for (auto& s : sfxCombos_) UnloadSound(s);
    CloseAudioDevice();
    ready_ = false;
}

void SoundEffects::playPickup() const { if (ready_ && !muted_) PlaySound(sfxPickup_); }
void SoundEffects::playPlace()  const { if (ready_ && !muted_) PlaySound(sfxPlace_); }
void SoundEffects::playCoin()   const { if (ready_ && !muted_) PlaySound(sfxCoin_); }
void SoundEffects::playWin()    const { if (ready_ && !muted_) PlaySound(sfxWin_); }

void SoundEffects::playCombo(int step) const {
    if (!ready_ || muted_) return;
    int idx = (step < 0) ? 0 : (step >= 6 ? 5 : step);
    PlaySound(sfxCombos_[idx]);
}

} // namespace ga