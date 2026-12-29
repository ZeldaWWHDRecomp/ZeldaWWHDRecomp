// SPDX-License-Identifier: MPL-2.0
// From AsadSi's Co-op 1.0 (MPL-2.0): coop_voice_codec.h.
//
// Online co-op's voice frames (coop_voice.cpp): a frame is 320 samples (20 ms at 16 kHz): {s16 first sample, u8 step
// index} and 160 bytes of 4-bit IMA ADPCM codes (the standard tables), two to a byte, low nibble first. No game here, so
// the decoder of another player's frames is fuzzed (runtime/tools/coop_fuzz_test.cpp).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

namespace mods::coop::voice {

constexpr int kFrame = 320, kFrameBytes = 3 + kFrame / 2;
constexpr uint8_t kStateKind = 4;  // the unreliable state the frames go in (coop_sync.h's kVoice)
// a voice packet: 1 to kPacketFrames whole frames (add_state keeps a tick's at most 1000 bytes)
constexpr size_t kPacketFrames = 6;
inline bool packet_ok(size_t n) { return n && n % kFrameBytes == 0 && n / kFrameBytes <= kPacketFrames; }

namespace codec {

inline constexpr int16_t kSteps[89] = {7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80,
    88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
    5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
    32767};
inline constexpr int8_t kIndex[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

// one ADPCM step: the code for `want` (encoding) or the sample for `code` (decoding), the predictor and index moved on
inline int adpcm(int& pred, int& index, int want, bool encode, int code = 0) {
    const int step = kSteps[index];
    if (encode) {
        int diff = want - pred;
        code = diff < 0 ? 8 : 0;
        diff = std::abs(diff);
        for (int bit = 4, s = step; bit; bit >>= 1, s >>= 1)
            if (diff >= s) code |= bit, diff -= s;
    }
    int delta = step >> 3;
    if (code & 4) delta += step;
    if (code & 2) delta += step >> 1;
    if (code & 1) delta += step >> 2;
    pred = std::clamp(pred + (code & 8 ? -delta : delta), -32768, 32767);
    index = std::clamp(index + kIndex[code & 7], 0, 88);
    return encode ? code : pred;
}

inline std::string encode(const int16_t* pcm) {
    std::string f(kFrameBytes, '\0');
    int pred = pcm[0], index = 0;
    // the first index from the frame's loudness, so a loud start is not clipped while the steps catch up
    double rms = 0;
    for (int i = 0; i < kFrame; i++) rms += (double)pcm[i] * pcm[i];
    rms = std::sqrt(rms / kFrame);
    while (index < 60 && kSteps[index] < rms / 4) index++;
    memcpy(&f[0], &pcm[0], 2), f[2] = (char)index;
    for (int i = 0; i < kFrame; i++) {
        const int code = adpcm(pred, index, pcm[i], true);
        f[3 + i / 2] = (char)((uint8_t)f[3 + i / 2] | (i & 1 ? code << 4 : code));
    }
    return f;
}

inline void decode(const uint8_t* f, int16_t* pcm) {
    int16_t first;
    memcpy(&first, f, 2);
    int pred = first, index = std::min<int>(f[2], 88);
    for (int i = 0; i < kFrame; i++) pcm[i] = (int16_t)adpcm(pred, index, 0, false, i & 1 ? f[3 + i / 2] >> 4 : f[3 + i / 2] & 15);
}

}  // namespace codec

}  // namespace mods::coop::voice
