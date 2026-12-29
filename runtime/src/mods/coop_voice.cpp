// SPDX-License-Identifier: MPL-2.0
// Adapted from AsadSi's Co-op 1.0 (MPL-2.0): coop_voice.cpp.
//
// Online co-op's proximity voice chat (coop_voice.h).
#include "coop_voice.h"

#include <cmath>
#include <cstring>
#include <mutex>
#include <set>

#include "coop_block.h"
#include "coop_guard.h"
#include "coop_net.h"
#include "coop_voice_codec.h"
#include "coop_voice_mix.h"
#include "mods.h"
#include "runtime.h"
#include "guest_addr.h"
#include "../input.h"
#include "../input_map.h"
#include "../mic.h"

namespace mods::coop::voice {
namespace {

constexpr int kGateHold = 15;          // frames the gate stays open after the last loud one (300 ms)
constexpr double kGateLevel = 600;     // RMS of a frame (of 32767) that opens it
constexpr float kFrameRate = 60, kFrameBurst = 100;  // frames a second one player may make this game play (50 are sent)

bool g_on = false;
int g_hold = 0;
int16_t g_rec[kFrame];
int g_rec_n = 0;
guard::Bucket g_frames[net::kMaxPlayers];
std::mutex g_mu;  // g_status and g_muted: the game thread and the menu
std::string g_status = "Voice chat: off";
std::set<std::string> g_muted;

void set_status(std::string s) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_status = std::move(s);
}

bool talk_key_held() {
    const input_map::ShortcutKey k = input_map::current().shortcuts[input_map::kTalk].keys[0];
    bool keys[256] = {};
    input::held_keys(keys);
    return k.code >= 0 && k.code < 256 && keys[k.code];
}

// the camera: where the voices are heard from (the view matrix j3dSys holds: its first row is the camera's right)
void listen() {
    float V[12];
    for (int i = 0; i < 12; i++) {
        const uint32_t w = ld32(GD(0x104B45F8) + 4 * i);
        memcpy(&V[i], &w, 4);
        if (!std::isfinite(V[i]) || std::fabs(V[i]) > 1e7f) return;
    }
    const float eye[3] = {-(V[0] * V[3] + V[4] * V[7] + V[8] * V[11]), -(V[1] * V[3] + V[5] * V[7] + V[9] * V[11]),
                          -(V[2] * V[3] + V[6] * V[7] + V[10] * V[11])};
    mix::listener(eye, V);
}

}  // namespace

void step(bool on, bool ptt, bool live) {
    static bool failed = false;  // (the microphone not tried again while the setting stays on)
    if (!on) {
        if (g_on) mic::want_pcm(false), mix::clear(), g_on = false, g_hold = g_rec_n = 0;
        failed = false;
        set_status("Voice chat: off");
        return;
    }
    listen();
    if (!g_on) {
        g_on = true;
        mods::trace("coop: voice chat on");
        if (!failed) mic::want_pcm(true);
    }
    // declined or no device: said, and the device let go; the others are still heard
    if (const mic::State st = mic::state(); !failed && (st == mic::kDenied || st == mic::kUnavailable)) {
        failed = true;
        mic::want_pcm(false);
        mods::trace("coop: voice chat: %s", st == mic::kDenied ? "microphone not allowed" : "no microphone");
        set_status(st == mic::kDenied ? "Voice chat: the microphone was not allowed (system settings)" : "Voice chat: no microphone");
    }
    if (failed) return;
    set_status(mic::state() == mic::kOpen ? ptt ? "Voice chat: on, hold the talk key" : "Voice chat: on" : "Voice chat: opening the microphone");
    const bool held = !ptt || talk_key_held();
    static uint32_t sent = 0, told = 0;
    int16_t got[kFrame];
    for (size_t n; (n = mic::take_pcm(got, kFrame - g_rec_n)) > 0;) {
        memcpy(g_rec + g_rec_n, got, n * sizeof(int16_t));
        if ((g_rec_n += (int)n) < kFrame) continue;
        g_rec_n = 0;
        double rms = 0;
        for (const int16_t s : g_rec) rms += (double)s * s;
        g_hold = std::sqrt(rms / kFrame) > kGateLevel ? kGateHold : std::max(0, g_hold - 1);
        if (live && held && (ptt || g_hold)) net::add_state(kStateKind, codec::encode(g_rec)), sent++;
    }
    if (const uint32_t now = net::now_ms(); sent && now - told > 2000) mods::trace("coop: voice: %u frames sent", sent), sent = 0, told = now;
}

int received(int from, const uint8_t* d, size_t n, const float* at) {
    // (nothing plays with voice chat off; a blocked or muted player is not heard)
    if (!g_on || !at || from < 0 || from >= net::kMaxPlayers || !packet_ok(n) || block::silent_id(from) || muted(net::name(from))) return 0;
    int16_t pcm[kFrame];
    int played = 0;
    for (size_t o = 0; o + kFrameBytes <= n; o += kFrameBytes) {
        if (!g_frames[from].take(net::now_ms(), kFrameRate, kFrameBurst)) break;
        codec::decode(d + o, pcm);
        mix::stream(from, pcm, kFrame, mic::kPcmRate, at[0], at[1] + 80, at[2]);  // (at his head)
        played++;
    }
    return played;
}

void mute(const std::string& name, bool on) {
    std::lock_guard<std::mutex> lk(g_mu);
    if (on) g_muted.insert(name);
    else g_muted.erase(name);
}
bool muted(const std::string& name) {
    std::lock_guard<std::mutex> lk(g_mu);
    return g_muted.count(name) != 0;
}
std::string status() {
    std::lock_guard<std::mutex> lk(g_mu);
    return g_status;
}

}  // namespace mods::coop::voice
