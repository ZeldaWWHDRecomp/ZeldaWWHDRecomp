// SPDX-License-Identifier: MPL-2.0
// Adapted from AsadSi's Co-op 1.0 (MPL-2.0): coop_voice.h.
//
// Online co-op's proximity voice chat (docs/online-coop.md), direct play only. Off by default; with it off nothing is
// recorded or sent and nobody's voice is played. While it is on, the microphone (the port's service, mic.h) is sent in
// 20 ms frames whenever this player speaks (a level gate with 300 ms of hold, or only while the push-to-talk key is
// held), each frame IMA ADPCM on its own (64 kbit/s while talking, nothing in silence), with the unreliable states (a
// lost packet is a short gap, never a delay). The others play it at that player's puppet: louder near, quiet far,
// panned from the camera. No echo cancellation: headphones.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace mods::coop::voice {

// every step: `on` the setting and a direct session running; `ptt` push-to-talk; `live` this game plays with the others
void step(bool on, bool ptt, bool live);
// another player's packet; `at` their puppet's place here, null when it is not shown here. Out: the frames played
int received(int from, const uint8_t* d, size_t n, const float* at);
// (any thread) a player whose voice this player doesn't want to hear, by name, until the game closes
void mute(const std::string& name, bool on);
bool muted(const std::string& name);
std::string status();  // (a copy: any thread) for the menu: "Voice chat: on", "Microphone: not allowed"

}  // namespace mods::coop::voice
