// Music, Sound effects, Voices and Ambience volumes (Settings > Audio), applied inside the game's own sound
// engines on top of its own volumes, before Master volume (hooks_audio_mix.cpp).
#pragma once
#include <cstdint>

namespace audio {

enum class Sound { kMusic, kEffects, kVoices, kAmbience };
constexpr int kSoundKinds = 4;

// 0..1. Applied live; saved for the next start when `save` is set (a slider saves once on release).
float sound_volume(Sound kind);
void set_sound_volume(Sound kind, float gain, bool save = true);
void load_sound_volumes();  // the saved values (audio::init)
uint32_t music_changes();   // counts changes of Music (sequences recompute their volume after one)
const char* sound_key(Sound kind);  // its settings.ini key, e.g. audioMusicVolume

}  // namespace audio
