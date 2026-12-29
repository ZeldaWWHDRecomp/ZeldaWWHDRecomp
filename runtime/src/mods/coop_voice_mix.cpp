// SPDX-License-Identifier: MPL-2.0
// Adapted from AsadSi's Co-op 1.0 (MPL-2.0): sfx.cpp's live streams.
//
// The other players' voices in the game's output (coop_voice_mix.h).
#include "coop_voice_mix.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>

namespace mods::coop::voice::mix {
namespace {

struct Stream { std::deque<float> q; int rate = 16000; double pos = 0; bool playing = false; float x = 0, y = 0, z = 0; };
std::mutex g_mu;
std::map<int, Stream> g_streams;
float g_eye[3] = {}, g_right[3] = {1, 0, 0};
constexpr float kNear = 600, kFar = 5000;  // full volume within kNear, silent beyond kFar

// test aid: WWHD_COOP_VOICE_DUMP=<file>, the voices alone as they are added (48 kHz stereo s16)
FILE* dump() {
    static FILE* f = [] {
        const char* e = getenv("WWHD_COOP_VOICE_DUMP");
        return e ? fopen(e, "wb") : nullptr;
    }();
    return f;
}

}  // namespace

void stream(int key, const int16_t* pcm, int n, int rate, float x, float y, float z) {
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return;  // (its gains would be NaN: noise)
    std::lock_guard<std::mutex> lk(g_mu);
    Stream& st = g_streams[key];
    st.rate = rate, st.x = x, st.y = y, st.z = z;
    for (int i = 0; i < n; i++) st.q.push_back(pcm[i]);
    while (st.q.size() > (size_t)rate * 2 / 5) st.q.pop_front();
    if (!st.playing && st.q.size() >= (size_t)rate * 3 / 50) st.playing = true, st.pos = 0;
}

void listener(const float eye[3], const float right[3]) {
    std::lock_guard<std::mutex> lk(g_mu);
    memcpy(g_eye, eye, sizeof g_eye), memcpy(g_right, right, sizeof g_right);
}

void clear() {
    std::lock_guard<std::mutex> lk(g_mu);
    g_streams.clear();
}

void output(int16_t* pcm, int frames, int channels) {
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_streams.empty() || channels < 2) return;
    FILE* f = dump();
    for (auto& [key, st] : g_streams) {
        if (!st.playing) continue;
        const float dx = st.x - g_eye[0], dy = st.y - g_eye[1], dz = st.z - g_eye[2], d = std::sqrt(dx * dx + dy * dy + dz * dz);
        const float gain = std::clamp((kFar - d) / (kFar - kNear), 0.f, 1.f);
        const float pan = d > 1 ? std::clamp((dx * g_right[0] + dy * g_right[1] + dz * g_right[2]) / d, -1.f, 1.f) : 0;
        const float gl = gain * std::sqrt(0.5f * (1 - pan)), gr = gain * std::sqrt(0.5f * (1 + pan));
        const double step = st.rate / 48000.0;
        for (int i = 0; i < frames; i++) {
            if (st.pos + 1 >= st.q.size()) { st.playing = false; break; }  // (ran dry: queues again)
            const size_t k = (size_t)st.pos;
            const float t = (float)(st.pos - k), v = st.q[k] + (st.q[k + 1] - st.q[k]) * t;
            const int16_t add[2] = {(int16_t)(v * gl), (int16_t)(v * gr)};
            for (int ch = 0; ch < 2; ch++)
                pcm[i * channels + ch] = (int16_t)std::clamp<int>(pcm[i * channels + ch] + add[ch], -32768, 32767);
            if (f) fwrite(add, sizeof add, 1, f);
            st.pos += step;
        }
        const size_t used = (size_t)st.pos;
        st.q.erase(st.q.begin(), st.q.begin() + std::min(used, st.q.size()));
        st.pos -= (double)used;
    }
    if (f) fflush(f);
}

}  // namespace mods::coop::voice::mix
