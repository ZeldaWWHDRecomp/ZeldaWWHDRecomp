// SPDX-License-Identifier: MPL-2.0
// Adapted from AsadSi's Co-op 1.0 (MPL-2.0): the live streams of sfx.h.
//
// The other players' voices mixed into the game's output (hle/ax.cpp, after its final mix), each at a place in the
// world, panned and attenuated from the camera.
#pragma once
#include <cstdint>

namespace mods::coop::voice::mix {

// mono PCM16 at `rate` added to `key`'s queue, played at world (x, y, z) once 60 ms are queued (a gap plays as silence
// and queues again); over 400 ms behind is dropped
void stream(int key, const int16_t* pcm, int n, int rate, float x, float y, float z);
void listener(const float eye[3], const float right[3]);  // the camera: where it is and its right-hand axis
void clear();                                             // every stream dropped
void output(int16_t* pcm, int frames, int channels);      // AX frame thread: adds them at 48 kHz (first two channels)

}  // namespace mods::coop::voice::mix
