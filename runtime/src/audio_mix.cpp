// Music, Sound effects, Voices and Ambience volumes: the settings. The game's sound engines apply them
// (hooks_audio_mix.cpp).
#include "audio_mix.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <string>

#include "overlay/hostui.h"

namespace audio {
namespace {

constexpr const char* kKeys[kSoundKinds] = {"audioMusicVolume", "audioEffectsVolume", "audioVoicesVolume",
                                            "audioAmbienceVolume"};
std::atomic<float> g_volume[kSoundKinds] = {1, 1, 1, 1};
std::atomic<uint32_t> g_music_changes{0};

}  // namespace

float sound_volume(Sound kind) { return g_volume[int(kind)].load(std::memory_order_relaxed); }
uint32_t music_changes() { return g_music_changes.load(std::memory_order_relaxed); }
const char* sound_key(Sound kind) { return kKeys[int(kind)]; }

void set_sound_volume(Sound kind, float gain, bool save) {
    gain = std::isfinite(gain) ? std::clamp(gain, 0.0f, 1.0f) : 1.0f;
    if (g_volume[int(kind)].exchange(gain) != gain && kind == Sound::kMusic) g_music_changes++;
    if (save) hostui::set(kKeys[int(kind)], std::to_string(int(std::lround(gain * 100.0f))));
}

void load_sound_volumes() {
    for (int i = 0; i < kSoundKinds; i++) {
        std::string saved;
        if (!hostui::get(kKeys[i], saved)) continue;
        char* end = nullptr;
        const float percent = std::strtof(saved.c_str(), &end);
        if (end != saved.c_str() && std::isfinite(percent)) set_sound_volume(Sound(i), percent / 100.0f, false);
    }
}

}  // namespace audio
