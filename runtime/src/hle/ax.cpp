#if WWHD_ONLINE
#include "../mods/coop_voice_mix.h"
#endif
#include "../game_clock.h"
// snd_core (AX): voices, the 3 ms audio frame, mixing and output.
//
// Every frame (96 samples at 32 kHz) each playing voice is decoded (ADPCM/PCM16/PCM8),
// resampled, run through its volume envelope and filters and mixed into the buses (main + 3 aux)
// of two devices: the TV and the (first) GamePad, each with its own device mix per voice. The
// game's aux effects (reverb...) and final-mix callbacks run on each device's result, which is
// upsampled to 48 kHz and sent to the host as stereo or discrete 5.1: the TV, or in Off-TV Play (the game moves
// its sound to the GamePad) TV + GamePad (audio_output_mode.h).
// Behaviour follows Cemu's snd_core (ax_mix.cpp, ax_ist.cpp, ax_aux.cpp).
#include "../platform/host.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#include "../audio_output_mode.h"
#include "guest_addr.h"
#include "../audio_out.h"
#include "../audio_channels.h"
#include "../dsp_overload_guard.h"
#include "../remote_pad/remote_pad.h"
#include "../runtime.h"
#include "../fixed_seed.h"
#include "ax_resample.h"

namespace interp { const char* phase_name(); }

namespace {

constexpr int kMaxVoices = 96;
constexpr int kSamples = 96;       // per frame at 32 kHz
constexpr int kSamples48 = 144;    // per frame at 48 kHz
constexpr int kTvChannels = 6, kDrcChannels = 4, kBuses = 4, kAuxBuses = 3;
constexpr auto kFramePeriod = std::chrono::microseconds(3000);

// AXVPB (guest) offsets
constexpr uint32_t kVpbIndex = 0x00, kVpbState = 0x04, kVpbPriority = 0x1C, kVpbCallback = 0x20, kVpbUser = 0x24,
                   kVpbOffsets = 0x34, kVpbCallbackEx = 0x48;
constexpr uint32_t kVpbSize = 0x58;

enum Format : uint16_t { ADPCM = 0, PCM16 = 0x0A, PCM8 = 0x19 };
// FILTER_TAP: the DSP's 4-tap SRC at its full band (also every voice of an older save state); TAP_34 / TAP_12 its
// narrower sets (ax_resample.h), as AXSetVoiceSrcType picks them
enum FilterMode : uint16_t { FILTER_TAP = 0, FILTER_LINEAR = 1, FILTER_NONE = 2, FILTER_TAP_34 = 3, FILTER_TAP_12 = 4 };

struct ChMix {
    uint16_t vol = 0;
    int16_t delta = 0;
};

struct Voice {
    bool acquired = false;
    uint32_t vpb = 0;
    uint32_t state = 0;  // 1 = playing
    uint16_t type = 0;   // 0 normal, 1 stream (keeps ADPCM history across loops)
    // offsets, absolute in format units (bytes / halfwords / nibbles) like the DSP sees them
    uint16_t format = 0, loop = 0;
    uint32_t loop_abs = 0, end_abs = 0, cur_abs = 0, samples = 0;
    uint32_t loop_count = 0;
    // ADPCM decoder
    int16_t coef[16] = {};
    uint16_t scale = 0;
    int16_t yn1 = 0, yn2 = 0;
    uint16_t loop_scale = 0;
    int16_t loop_yn1 = 0, loop_yn2 = 0;
    // sample rate conversion (16.16 ratio)
    uint16_t filter = FILTER_TAP;
    uint32_t ratio = 0x10000, frac = 0;
    int32_t prev = 0, cur = 0;
    // volume envelope
    uint16_t ve_vol = 0x8000;
    int16_t ve_delta = 0;
    // filters
    uint16_t lpf_on = 0;
    int16_t lpf_yn1 = 0, lpf_a0 = 0, lpf_b0 = 0;
    uint16_t bq_on = 0;
    int16_t bq_b0 = 0, bq_b1 = 0, bq_b2 = 0, bq_a1 = 0, bq_a2 = 0;
    float bq_xn1 = 0, bq_xn2 = 0, bq_yn1 = 0, bq_yn2 = 0;
    // TV device mix: [channel][bus]
    ChMix tv[kTvChannels][kBuses];
    // (the GamePad device mix is g_drc.mix: Voice keeps its layout in save states)
};

std::mutex g_ax_mutex;
Voice g_voices[kMaxVoices];
// the 4-tap SRC's two older history samples per voice (Voice::prev / cur are the newer two). Host scratch, outside
// Voice so save states keep their layout; cleared on acquire, AXSetVoiceSrc and a state load
int32_t g_src_old[kMaxVoices][2] = {};
// test aid WWHD_AX_LINEAR=1: the straight-line SRC and 32 -> 48 kHz of before (before/after captures with one build)
bool ax_linear() {
    static const bool on = [] {
        const char* e = getenv("WWHD_AX_LINEAR");
        const bool v = e && *e == '1';
        if (v) LOG("[ax] WWHD_AX_LINEAR: straight-line rate conversion (test aid)");
        return v;
    }();
    return on;
}
uint32_t g_vpb_base = 0;
uint32_t g_app_frame_cb[64] = {};
uint32_t g_final_mix_cb[3] = {};
uint32_t g_aux_cb[kAuxBuses] = {}, g_aux_user[kAuxBuses] = {};
uint16_t g_aux_return[kAuxBuses] = {0x8000, 0x8000, 0x8000};
uint32_t g_upsample_stage[3] = {};  // 0 = before final mix (final mix sees 48 kHz)
std::atomic<bool> g_running{false};

// GamePad (DRC 0) device: per voice mix [channel L, R, SL, SR][bus], aux callbacks and returns.
// A second GamePad (deviceIndex 1) is not mixed: the game drives one.
struct DrcState {
    ChMix mix[kMaxVoices][kDrcChannels][kBuses];
    uint32_t aux_cb[kAuxBuses], aux_user[kAuxBuses];
    uint16_t aux_return[kAuxBuses];
};
DrcState g_drc = {{}, {}, {}, {0x8000, 0x8000, 0x8000}};
audio::OutputSelect g_output;  // which device mixes the host hears

// ------------------------------------------------------------------ offsets
uint32_t base_units(uint16_t fmt, uint32_t samples_ptr) {
    switch (fmt) {
    case ADPCM: return samples_ptr * 2;
    case PCM16: return samples_ptr / 2;
    default: return samples_ptr;
    }
}

// mirror the playback position into the guest VPB (offsets relative to the sample buffer)
void write_offsets(const Voice& v) {
    uint32_t o = v.vpb + kVpbOffsets, b = base_units(v.format, v.samples);
    st16(o + 0, v.format);
    st16(o + 2, v.loop);
    st32(o + 4, v.loop_abs - b);
    st32(o + 8, v.end_abs - b);
    st32(o + 0xC, v.cur_abs - b);
    st32(o + 0x10, v.samples);
}

// ------------------------------------------------------------------ decoding
void voice_end(Voice& v) {
    if (v.loop) {
        v.cur_abs = v.loop_abs;
        v.loop_count++;
        if (v.format == ADPCM) {
            v.scale = v.loop_scale;
            if (v.type == 0) { v.yn1 = v.loop_yn1; v.yn2 = v.loop_yn2; }
        }
    } else {
        v.state = 0;
    }
}

// next source sample (s16 range); 0 once the voice has stopped
int32_t next_sample(Voice& v) {
    if (!v.state) return 0;
    int32_t s;
    switch (v.format) {
    case ADPCM: {
        uint32_t off = v.cur_abs;
        if ((off & 15) < 2) {  // frame header: predictor/scale byte
            off &= ~15u;
            v.scale = *mem::ptr(off >> 1);
            off += 2;
        }
        uint8_t byte = *mem::ptr(off >> 1);
        int32_t nib = (off & 1) ? (int8_t)(byte << 4) >> 4 : (int8_t)byte >> 4;
        int ci = (v.scale >> 4) & 7;
        int32_t val = ((nib << 11) * (1 << (v.scale & 15)) + v.coef[ci * 2] * v.yn1 + v.coef[ci * 2 + 1] * v.yn2 + 0x400) >> 11;
        s = std::clamp(val, -32768, 32767);
        v.yn2 = v.yn1;
        v.yn1 = (int16_t)s;
        uint32_t end = v.end_abs;
        if ((end & 15) < 2) end += 2 - (end & 15);  // unreachable header position (see Cemu)
        if (off == end) voice_end(v);
        else v.cur_abs = off + 1;
        return s;
    }
    case PCM16: s = (int16_t)ld16(v.cur_abs * 2); break;
    case PCM8: s = (int8_t)*mem::ptr(v.cur_abs) << 8; break;
    default: v.state = 0; return 0;
    }
    if (v.cur_abs == v.end_abs) voice_end(v);
    else v.cur_abs++;
    return s;
}

// decode one frame into out (samples scaled by 256, as the DSP mixes)
void decode(Voice& v, float* out) {
    if (v.filter == FILTER_NONE) {
        for (int i = 0; i < kSamples; i++) out[i] = (float)(next_sample(v) * 256);
        return;
    }
    uint32_t ratio = std::min<uint32_t>(v.ratio, 0x80000);
    if (v.filter == FILTER_LINEAR || ax_linear()) {
        for (int i = 0; i < kSamples; i++) {
            v.frac += ratio;
            while (v.frac >= 0x10000) {
                v.prev = v.cur;
                v.cur = next_sample(v);
                v.frac -= 0x10000;
            }
            float f = v.frac / 65536.0f;
            out[i] = ((float)v.prev + (float)(v.cur - v.prev) * f) * 256.0f;
        }
        return;
    }
    // the DSP's 4-tap polyphase SRC (ax_resample.h): history h0 h1 (g_src_old) prev cur, the point between h1 and prev
    const auto& t = ax_resample::taps(v.filter == FILTER_TAP_34 ? 1 : v.filter == FILTER_TAP_12 ? 2 : 0);
    int32_t* old = g_src_old[&v - g_voices];
    for (int i = 0; i < kSamples; i++) {
        v.frac += ratio;
        while (v.frac >= 0x10000) {
            old[0] = old[1];
            old[1] = v.prev;
            v.prev = v.cur;
            v.cur = next_sample(v);
            v.frac -= 0x10000;
        }
        const float* c = t.c[(v.frac >> 10) & (ax_resample::kPhases - 1)];
        out[i] = (c[0] * (float)old[0] + c[1] * (float)old[1] + c[2] * (float)v.prev + c[3] * (float)v.cur) * 256.0f;
    }
}

void apply_envelope(Voice& v, float* s) {
    if (v.ve_vol == 0x8000 && v.ve_delta == 0) return;
    float vol = v.ve_vol / 32768.0f, d = v.ve_delta / 32768.0f;
    for (int i = 0; i < kSamples; i++) {
        vol += d;
        s[i] *= vol;
    }
    if (v.ve_delta) v.ve_vol = (uint16_t)std::clamp<int32_t>((int32_t)v.ve_vol + v.ve_delta * kSamples, 0, 0xFFFF);
}

void apply_biquad(Voice& v, float* s) {
    if (!v.bq_on) return;
    float b0 = v.bq_b0 / 16384.0f, b1 = v.bq_b1 / 16384.0f, b2 = v.bq_b2 / 16384.0f;
    float a1 = v.bq_a1 / 16384.0f, a2 = v.bq_a2 / 16384.0f;
    for (int i = 0; i < kSamples; i++) {
        float x = s[i] / 256.0f;
        float y = b0 * x + b1 * v.bq_xn1 + b2 * v.bq_xn2 + a1 * v.bq_yn1 + a2 * v.bq_yn2;
        s[i] = y * 256.0f;
        y = std::clamp(y, -32768.0f, 32767.0f);
        v.bq_yn2 = v.bq_yn1;
        v.bq_xn2 = v.bq_xn1;
        v.bq_yn1 = y;
        v.bq_xn1 = x;
    }
}

void apply_lpf(Voice& v, float* s) {
    if (!v.lpf_on) return;
    float a0 = v.lpf_a0 / 32767.0f, b0 = v.lpf_b0 / 32767.0f;
    float prev = v.lpf_yn1 * 256.0f / 32767.0f;
    for (int i = 0; i < kSamples; i++) {
        s[i] = a0 * s[i] - b0 * prev;
        prev = s[i];
    }
    v.lpf_yn1 = (int16_t)std::clamp(prev / 256.0f * 32767.0f, -32768.0f, 32767.0f);
}

// ------------------------------------------------------------------ mixing
float g_tv_bus[kBuses][kTvChannels][kSamples];
float g_drc_bus[kBuses][kDrcChannels][kSamples];
// Host-only scratch, deliberately outside Voice/DrcState and save-state serialization.
float g_gamepad_only[2][kSamples];
ax_resample::UpHist g_gamepad_only_hist[2] = {};
double g_sfx_energy = 0;   // stats: output of non-stream voices
uint32_t g_sfx_started = 0;

void mix_into(const float* in, float* out, ChMix& m) {
    float vol = m.vol / 32768.0f;
    if (m.delta) {
        float d = m.delta / 32768.0f;
        for (int i = 0; i < kSamples; i++) {
            vol += d;
            out[i] += in[i] * vol;
        }
        m.vol = (uint16_t)std::clamp(vol * 32768.0f, 0.0f, 65535.0f);
    } else {
        for (int i = 0; i < kSamples; i++) out[i] += in[i] * vol;
    }
}

// debug: WWHD_AX_STATS=1 logs the active voices about once a second
void log_stats() {
    static bool on = getenv("WWHD_AX_STATS") != nullptr;
    static int frame = 0;
    if (!on || ++frame % 333) return;
    int n = 0, fmt[3] = {}, filt[3] = {}, loops = 0, streams = 0;
    for (Voice& v : g_voices) {
        if (!v.acquired || v.state != 1) continue;
        n++;
        fmt[v.format == ADPCM ? 0 : v.format == PCM16 ? 1 : 2]++;
        filt[v.filter]++;
        loops += v.loop != 0;
        streams += v.type == 1;
    }
    uint64_t ur, dr;
    audio::stats(ur, dr);
    LOG("[ax] device queue %d frames, underrun %llu, dropped %llu", audio::buffered_frames(), (unsigned long long)ur,
        (unsigned long long)dr);
    LOG("[ax] sfx started %u, sfx mean level %.1f", g_sfx_started, g_sfx_energy / (333.0 * kSamples));
    g_sfx_energy = 0;
    LOG("[ax] %d playing: adpcm %d pcm16 %d pcm8 %d | tap %d linear %d none %d | looping %d stream %d | aux cb %d%d%d final mix %d%d",
        n, fmt[0], fmt[1], fmt[2], filt[0], filt[1], filt[2], loops, streams, !!g_aux_cb[0], !!g_aux_cb[1], !!g_aux_cb[2],
        !!g_final_mix_cb[0], !!g_final_mix_cb[1]);
    LOG("[ax] GamePad aux cb %d%d%d, host plays %s", !!g_drc.aux_cb[0], !!g_drc.aux_cb[1], !!g_drc.aux_cb[2],
        g_output.play_drc ? (g_output.play_tv ? "TV + GamePad" : "GamePad") : "TV");
}

void process_voices() {
    log_stats();
    memset(g_tv_bus, 0, sizeof g_tv_bus);
    memset(g_drc_bus, 0, sizeof g_drc_bus);
    memset(g_gamepad_only, 0, sizeof g_gamepad_only);
    static uint64_t block = 0;
    const uint64_t trace_block = block++;
    float buf[kSamples];
    for (Voice& v : g_voices) {
        if (!v.acquired || v.state != 1) continue;
        decode(v, buf);
        apply_envelope(v, buf);
        apply_biquad(v, buf);
        apply_lpf(v, buf);
        if (v.type == 0) {
            float tv = 0;
            for (int ch = 0; ch < 2; ch++) tv += v.tv[ch][0].vol / 32768.0f;
            for (int i = 0; i < kSamples; i++) g_sfx_energy += std::fabs(buf[i] / 256.0f) * tv;
        }
        auto& drc = g_drc.mix[&v - g_voices];
        const bool pad_only = audio::gamepad_only_voice(v.tv, drc);
        if (pad_only) {
            // Copy the ramp: the real device mix below advances it exactly once.
            // Menu effects use the dry main L/R bus; do not replay stream final-mix callbacks.
            for (int ch = 0; ch < 2; ++ch) {
                ChMix mix = drc[ch][0];
                mix_into(buf, g_gamepad_only[ch], mix);
            }
        }
        // Opt-in diagnostic: inspect every channel/bus before mix_into advances deltas.
        static const bool trace_pad = getenv("WWHD_AX_GAMEPAD_TRACE") != nullptr;
        if (trace_pad && g_output.play_tv && !g_output.play_drc) {
            if (pad_only) {
                LOG("[ax-pad] block=%llu time=%llu voice=%d format=%u samples=%08X envelope=%u/%d",
                    (unsigned long long)trace_block, (unsigned long long)timebase::now(), int(&v - g_voices), v.format, v.samples, v.ve_vol, v.ve_delta);
                for (int ch = 0; ch < kDrcChannels; ++ch)
                    for (int bus = 0; bus < kBuses; ++bus)
                        if (drc[ch][bus].vol || drc[ch][bus].delta)
                            LOG("[ax-pad] ch=%d bus=%d vol=%u delta=%d", ch, bus, drc[ch][bus].vol, drc[ch][bus].delta);
            }
        }
        for (int c = 0; c < kTvChannels; c++)
            for (int b = 0; b < kBuses; b++)
                if (v.tv[c][b].vol || v.tv[c][b].delta) mix_into(buf, g_tv_bus[b][c], v.tv[c][b]);
        for (int c = 0; c < kDrcChannels; c++)
            for (int b = 0; b < kBuses; b++)
                if (drc[c][b].vol || drc[c][b].delta) mix_into(buf, g_drc_bus[b][c], drc[c][b]);
        if (!v.state) st32(v.vpb + kVpbState, 0);
        st32(v.vpb + kVpbOffsets + 0xC, v.cur_abs - base_units(v.format, v.samples));
    }
}

// ------------------------------------------------------------------ aux, final mix, output (guest buffers)
struct GuestBuffers {
    uint32_t aux[2][kAuxBuses];  // per aux frame and bus: 6 channels x 96 int32
    uint32_t aux_ptrs = 0, aux_info = 0;
    uint32_t tv48 = 0, tv_ptrs = 0, tv_param = 0;     // 6 channels x 144 int32
    uint32_t drc48 = 0, drc_ptrs = 0, drc_param = 0;  // 8 channels x 144 int32
} G;
int g_aux_frame = 0;
ax_resample::UpHist g_up_hist[kTvChannels] = {};
// GamePad aux buffers (per aux frame and bus: 4 channels x 96 int32). Host scratch memory, not
// runtime_alloc: they only carry one frame to the next, and new runtime objects would change the
// layout that save states check.
uint32_t g_drc_aux[2][kAuxBuses] = {};
int g_drc_aux_idle[kAuxBuses] = {};  // frames without GamePad aux input (the effect is skipped)
ax_resample::UpHist g_drc_up_hist[kDrcChannels] = {};
ax_resample::UpHist g_post_hist[2][kTvChannels] = {};  // upsampling after the final mix: [device][AX channel]

void init_buffers() {
    for (auto& f : G.aux)
        for (auto& b : f) {
            b = mem::runtime_alloc(4 * kTvChannels * kSamples48, 64);
            memset(mem::ptr(b), 0, 4 * kTvChannels * kSamples48);
        }
    G.aux_ptrs = mem::runtime_alloc(4 * kTvChannels, 32);
    G.aux_info = mem::runtime_alloc(8, 32);
    G.tv48 = mem::runtime_alloc(4 * kTvChannels * kSamples48, 64);
    G.tv_ptrs = mem::runtime_alloc(4 * kTvChannels, 32);
    G.tv_param = mem::runtime_alloc(0x10, 32);
    G.drc48 = mem::runtime_alloc(4 * kDrcChannels * 2 * kSamples48, 64);
    G.drc_ptrs = mem::runtime_alloc(4 * kDrcChannels * 2, 32);
    G.drc_param = mem::runtime_alloc(0x10, 32);
    for (auto& f : g_drc_aux)
        for (auto& b : f) b = mem::host_alloc(4 * kDrcChannels * kSamples, 64);  // zeroed
    g_output.source = audio::OutputSelect::parse(getenv("WWHD_AUDIO_OUTPUT"));
}

// The game's output mode, from its sound player's master faders (audio_output_mode.h): the player
// is ((sound manager 1018EC64)->+0x10)->+4 (Snd_player 020307F8 -> 0202BF78 -> 0202BC80), its
// TV fader at +0x194 and GamePad fader at +0x1AC (Player_fadeMaster 0202F14C).
bool guest_obj(uint32_t a) { return a >= mem::kMem2Start && a < mem::kMem2End - 0x400 && !(a & 3); }
bool read_game_faders(audio::Fader& tv, audio::Fader& drc) {
    uint32_t mgr = ld32(GD(0x1018EC64));
    if (!guest_obj(mgr)) return false;
    uint32_t x = ld32(mgr + 0x10);
    if (!guest_obj(x)) return false;
    uint32_t player = ld32(x + 4);
    if (!guest_obj(player)) return false;
    auto fader = [](uint32_t f) {
        audio::Fader r;
        uint32_t v = ld32(f), t = ld32(f + 4);
        memcpy(&r.value, &v, 4);
        memcpy(&r.target, &t, 4);
        r.frames = ld32(f + 0xC);
        return r;
    };
    tv = fader(player + 0x194);
    drc = fader(player + 0x1AC);
    return true;
}

void update_output_mode() {
    audio::Fader tv, drc;
    bool ok = read_game_faders(tv, drc);
    bool before = g_output.play_drc;
    g_output.update(ok, tv, drc);
    static const bool trace_pad = getenv("WWHD_AX_GAMEPAD_TRACE") != nullptr;
    static float last_tv = -1, last_drc = -1;
    if (trace_pad && ok && (tv.value != last_tv || drc.value != last_drc)) {
        LOG("[ax-pad-mode] TV=%.3f->%.3f GamePad=%.3f->%.3f selected=%d final=%08X/%08X",
            tv.value, tv.goal(), drc.value, drc.goal(), g_output.play_gamepad_only, g_final_mix_cb[0], g_final_mix_cb[1]);
        last_tv = tv.value; last_drc = drc.value;
    }
    static bool stats = getenv("WWHD_AX_STATS") != nullptr;
    if (stats && g_output.play_drc != before)
        LOG("[ax] host output: %s (TV fader %.2f -> %.2f, GamePad fader %.2f -> %.2f)",
            g_output.play_drc ? "TV + GamePad (Off-TV Play)" : "TV", tv.value, tv.goal(), drc.value, drc.goal());
}

// a GamePad aux effect without input for this long has finished its tail: it is not called (in
// TV play the GamePad buses are mostly silent; this keeps their effects from costing guest time)
constexpr int kDrcAuxIdleFrames = 1000;  // 3 s

// aux effects run one frame behind: process the buffers stored last frame
void run_aux_callbacks(Cpu* c) {
    int out = 1 - g_aux_frame;
    for (int b = 0; b < kAuxBuses; b++) {
        uint32_t buf = G.aux[out][b];
        if (!g_aux_cb[b]) {
            memset(mem::ptr(buf), 0, 4 * kTvChannels * kSamples);
            continue;
        }
        for (int ch = 0; ch < kTvChannels; ch++) st32(G.aux_ptrs + 4 * ch, buf + 4 * ch * kSamples);
        st32(G.aux_info, kTvChannels);
        st32(G.aux_info + 4, kSamples);
        guest_call(c, g_aux_cb[b], {G.aux_ptrs, g_aux_user[b], G.aux_info});
    }
    for (int b = 0; b < kAuxBuses; b++) {
        uint32_t buf = g_drc_aux[out][b];
        // only while the host plays the GamePad mix (Off-TV Play), and not while idle
        if (!g_drc.aux_cb[b] || !g_output.play_drc || g_drc_aux_idle[b] > kDrcAuxIdleFrames) {
            memset(mem::ptr(buf), 0, 4 * kDrcChannels * kSamples);
            continue;
        }
        for (int ch = 0; ch < kDrcChannels; ch++) st32(G.aux_ptrs + 4 * ch, buf + 4 * ch * kSamples);
        st32(G.aux_info, kDrcChannels);
        st32(G.aux_info + 4, kSamples);
        guest_call(c, g_drc.aux_cb[b], {G.aux_ptrs, g_drc.aux_user[b], G.aux_info});
    }
}

void store_aux_input() {
    for (int b = 0; b < kAuxBuses; b++) {
        if (!g_aux_cb[b]) continue;
        uint32_t buf = G.aux[g_aux_frame][b];
        for (int ch = 0; ch < kTvChannels; ch++)
            for (int i = 0; i < kSamples; i++) st32(buf + 4 * (ch * kSamples + i), (uint32_t)((int32_t)g_tv_bus[b + 1][ch][i] >> 8));
    }
    for (int b = 0; b < kAuxBuses; b++) {
        if (!g_drc.aux_cb[b]) continue;
        uint32_t buf = g_drc_aux[g_aux_frame][b];
        bool any = false;
        for (int ch = 0; ch < kDrcChannels; ch++)
            for (int i = 0; i < kSamples; i++) {
                int32_t s = (int32_t)g_drc_bus[b + 1][ch][i] >> 8;
                any |= s != 0;
                st32(buf + 4 * (ch * kSamples + i), (uint32_t)s);
            }
        g_drc_aux_idle[b] = any ? 0 : std::min(g_drc_aux_idle[b] + 1, kDrcAuxIdleFrames + 1);
    }
}

// main bus + returned aux, in s16<<8 units
void merge_tv(int32_t out[kTvChannels][kSamples]) {
    int in = 1 - g_aux_frame;
    for (int ch = 0; ch < kTvChannels; ch++)
        for (int i = 0; i < kSamples; i++) {
            float s = g_tv_bus[0][ch][i];
            for (int b = 0; b < kAuxBuses; b++)
                if (g_aux_cb[b]) s += (float)((int32_t)ld32(G.aux[in][b] + 4 * (ch * kSamples + i)) << 8) * (g_aux_return[b] / 32768.0f);
            out[ch][i] = (int32_t)std::clamp(s, -2147483648.0f, 2147483520.0f);
        }
}

// the same for the GamePad
void merge_drc(int32_t out[kDrcChannels][kSamples]) {
    int in = 1 - g_aux_frame;
    for (int ch = 0; ch < kDrcChannels; ch++)
        for (int i = 0; i < kSamples; i++) {
            float s = g_drc_bus[0][ch][i];
            for (int b = 0; b < kAuxBuses; b++)
                if (g_drc.aux_cb[b])
                    s += (float)((int32_t)ld32(g_drc_aux[in][b] + 4 * (ch * kSamples + i)) << 8) * (g_drc.aux_return[b] / 32768.0f);
            out[ch][i] = (int32_t)std::clamp(s, -2147483648.0f, 2147483520.0f);
        }
}

// 32 -> 48 kHz (ax_resample.h: a polyphase low-pass; was Cemu's straight-line AXUpsampleLinear32To48)
void upsample(const int32_t* in, int32_t* out, ax_resample::UpHist& hist, int shift) {
    if (!ax_linear()) {
        ax_resample::upsample(in, kSamples, out, hist, shift);
        return;
    }
    float prev = hist.x[0];
    for (int i = 0; i < kSamples; i += 2) {
        float s0 = (float)in[i], s1 = (float)in[i + 1];
        *out++ = (int32_t)(prev * 0.66666669f + s0 * 0.33333331f) >> shift;
        *out++ = (int32_t)s0 >> shift;
        *out++ = (int32_t)(s1 * 0.66666669f + s0 * 0.33333331f) >> shift;
        prev = s1;
    }
    hist.x[0] = prev;
}

void call_final_mix(Cpu* c, int dev, uint32_t param, uint32_t ptrs, uint32_t data, int channels, int devices, int samples) {
    for (int i = 0; i < channels * devices; i++) st32(ptrs + 4 * i, data + 4 * i * samples);
    st32(param + 0, ptrs);
    st16(param + 4, channels);
    st16(param + 6, samples);
    st16(param + 8, devices);
    st16(param + 0xA, channels);
    if (g_final_mix_cb[dev]) guest_call(c, g_final_mix_cb[dev], {param});
}

// a device's final-mix input: its merged buses as s16-range int32 per channel, at 48 kHz when the
// device upsamples before the final mix; returns the samples per channel
int final_mix_input(const int32_t (*in)[kSamples], int channels, uint32_t data, bool before, ax_resample::UpHist* hist) {
    int n = before ? kSamples48 : kSamples;
    for (int ch = 0; ch < channels; ch++) {
        if (before) {
            int32_t tmp[kSamples48];
            upsample(in[ch], tmp, hist[ch], 8);
            for (int i = 0; i < n; i++) st32(data + 4 * (ch * n + i), (uint32_t)tmp[i]);
        } else {
            for (int i = 0; i < n; i++) st32(data + 4 * (ch * n + i), (uint32_t)(in[ch][i] >> 8));
        }
    }
    return n;
}

// A device's requested channels after its final mix, at 48 kHz.
void final_mix_lr(uint32_t data, int n, ax_resample::UpHist* hist, int32_t lr[][kSamples48], int channels = 2) {
    for (int ch = 0; ch < channels; ch++) {
        if (n == kSamples48) {
            for (int i = 0; i < kSamples48; i++) lr[ch][i] = (int32_t)ld32(data + 4 * (ch * n + i));
        } else {
            int32_t in[kSamples];
            for (int i = 0; i < kSamples; i++) in[i] = (int32_t)ld32(data + 4 * (ch * n + i));
            upsample(in, lr[ch], hist[ch], 0);
        }
    }
}

void output_frame(Cpu* c) {
    static int32_t tv[kTvChannels][kSamples], drc[kDrcChannels][kSamples];
    merge_tv(tv);
    merge_drc(drc);
    int n_tv = final_mix_input(tv, kTvChannels, G.tv48, g_upsample_stage[0] == 0, g_up_hist);
    call_final_mix(c, 0, G.tv_param, G.tv_ptrs, G.tv48, kTvChannels, 1, n_tv);
    // GamePad: DRC 0 mixed, DRC 1 silent (data: 4 channels of DRC 0, then 4 of DRC 1). Its final-mix
    // callback runs in every mode: the game's stream mixer keeps its GamePad position there.
    int n_drc = final_mix_input(drc, kDrcChannels, G.drc48, g_upsample_stage[1] == 0, g_drc_up_hist);
    memset(mem::ptr(G.drc48 + 4 * kDrcChannels * n_drc), 0, 4 * kDrcChannels * n_drc);
    call_final_mix(c, 1, G.drc_param, G.drc_ptrs, G.drc48, kDrcChannels, 2, n_drc);

    const int channels = audio::channels();
    int32_t tv_lr[kTvChannels][kSamples48], drc_lr[2][kSamples48], lr[2][kSamples48];
    final_mix_lr(G.tv48, n_tv, g_post_hist[0], tv_lr, channels);
    final_mix_lr(G.drc48, n_drc, g_post_hist[1], drc_lr);
    int32_t pad_lr[2][kSamples48];
    // Keep a separate resampling history even while disabled: toggling cannot leak a stale tail.
    for (int ch = 0; ch < 2; ++ch) {
        int32_t input[kSamples];
        for (int i = 0; i < kSamples; ++i)
            input[i] = (int32_t)std::clamp(g_gamepad_only[ch][i], -2147483648.0f, 2147483520.0f);
        upsample(input, pad_lr[ch], g_gamepad_only_hist[ch], 8);
    }
    // the iPhone GamePad's speaker (remote_pad.h): the GamePad mix goes to the phone, and the host plays
    // the TV mix alone, as a Wii U does (GamePad-only sounds and Off-TV Play from the GamePad)
    const bool remote_speaker = remote_pad::audio_wanted();
    if (remote_speaker) remote_pad::send_audio(drc_lr[0], drc_lr[1], kSamples48);
    const bool host_drc = g_output.play_drc && !remote_speaker;
    const float pad_gain = !remote_speaker && g_output.play_gamepad_only && audio::gamepad_sounds() ? audio::gamepad_sounds_volume() : 0.f;
    static const bool trace_pad = getenv("WWHD_AX_GAMEPAD_TRACE") != nullptr;
    static uint64_t output_block = 0;
    if (trace_pad) {
        double energy = 0; int32_t peak = 0;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < kSamples48; ++i) {
                const int32_t sample = pad_lr[ch][i];
                energy += double(sample) * sample;
                peak = std::max(peak, std::abs(sample));
            }
        if (peak) LOG("[ax-pad-level] block=%llu rms=%.3f peak=%d gain=%.3f", (unsigned long long)output_block,
                      std::sqrt(energy / (2 * kSamples48)), peak, pad_gain);
    }
    ++output_block;
    int16_t pcm[kSamples48 * kTvChannels];
    if (channels == 2) {
        // Preserve the original stereo path, including its rounding and fader rules.
        static const int32_t silent[kSamples48] = {};
        g_output.mix(tv_lr[0], tv_lr[1], remote_speaker ? silent : drc_lr[0], remote_speaker ? silent : drc_lr[1], kSamples48,
                     lr[0], lr[1]);
        for (int i = 0; i < kSamples48; ++i)
            for (int ch = 0; ch < 2; ++ch)
                pcm[i * 2 + ch] = int16_t(std::clamp<int64_t>(int64_t(lr[ch][i]) + int64_t(pad_lr[ch][i] * pad_gain), -32768, 32767));
    } else {
        for (int i = 0; i < kSamples48; ++i) {
            int32_t ax[kTvChannels];
            for (int ch = 0; ch < kTvChannels; ++ch)
                ax[ch] = tv_lr[ch][i];
            for (int ch = 0; ch < kTvChannels; ++ch)
                pcm[i * kTvChannels + ch] =
                    audio::tv_sample(ax, ch, g_output.play_tv,
                                     ch < 2 ? (host_drc ? drc_lr[ch][i] : 0) + int32_t(pad_lr[ch][i] * pad_gain) : 0,
                                     host_drc || pad_gain > 0);
        }
    }
#if WWHD_ONLINE
    mods::coop::voice::mix::output(pcm, kSamples48, channels);  // the other players' voices
#endif
    audio::push(pcm, kSamples48);
}

// The game's DSP overload check off (dsp_overload_guard.h): looping ambience no longer cuts out
// after a late audio frame. Checked every frame: a save state load brings the game's value back.
void keep_dsp_channels() {
    static const bool game_check = [] {
        const char* e = getenv("WWHD_DSP_KILL");
        bool on = e && *e && strcmp(e, "0") != 0;
        if (on) LOG("[ax] WWHD_DSP_KILL: the game's DSP overload check stays on");
        return on;
    }();
    static const uint32_t addr = GD(0x10170030);  // the 1.1 updateDSP reads (dsp_overload_guard.h)
    static bool logged = false;
    uint32_t word;
    if (!dsp_guard::replacement(ld32(addr), game_check, word)) return;
    st32(addr, word);
    if (!logged) {
        logged = true;
        LOG("[ax] DSP overload check off (ratio at %08X; WWHD_DSP_KILL=1 keeps it)", addr);
    }
}

// WWHD_TEST_STEP_CLOCK (test scenarios): the AX frames are clocked by the game's audio frame (step_clock_release, from
// the audio frame callback 020315CC: once per 30 Hz frame, also at N > 1) instead of the wall clock: 1000 / 30 / 3 =
// 11 1/9 AX frames (3 ms) per 30 Hz frame (an exact accumulator: 100 ninths a frame), so a sound's length in game frames
// (checkSound-style gates: the sploosh game's SE_FIRE) does not depend on the machine's speed or N (an N 4 run at 0.51x
// real time ended every sound after half as many frames). The release waits (at most 200 ms) until the frame's AX frames
// are done, so the game's next step sees them. Before the first release (boot) and after 500 ms without one, the
// frames keep the wall clock. Shipping (no step clock): unchanged. debug: WWHD_AX_WALL_CLOCK=1 keeps the wall clock.
std::mutex g_clk_mutex;
std::condition_variable g_clk_cv;
int64_t g_clk_budget = 0;      // AX frames released and not run yet
uint32_t g_clk_ninths = 0;     // the accumulator's remainder (ninths of an AX frame)
bool g_clk_started = false;    // a release arrived
std::chrono::steady_clock::time_point g_clk_last;
uint64_t g_clk_timeouts = 0, g_clk_wall = 0;
bool step_clocked() {
    static const bool on = [] {
        const char* w = getenv("WWHD_AX_WALL_CLOCK");
        bool v = fixed_seed::step_clock() && !(w && *w && strcmp(w, "0") != 0);
        if (v) LOG("[ax] WWHD_TEST_STEP_CLOCK: AX frames clocked by the game's audio frame (11 1/9 per 30 Hz frame)");
        return v;
    }();
    return on;
}
// the frame thread: wait for a released frame; true = run one now (false: the thread stops)
bool step_clock_take() {
    std::unique_lock<std::mutex> lk(g_clk_mutex);
    for (;;) {
        if (!g_running) return false;
        if (g_clk_budget > 0) {
            g_clk_budget--;
            return true;
        }
        const auto now = std::chrono::steady_clock::now();
        if (!g_clk_started || now - g_clk_last > std::chrono::milliseconds(500)) {
            lk.unlock();  // boot / no audio frames for a while: one wall-clock frame
            std::this_thread::sleep_for(std::chrono::microseconds(3000));
            g_clk_wall++;
            return true;
        }
        g_clk_cv.wait_for(lk, std::chrono::milliseconds(50));
    }
}
void step_clock_done() {
    std::lock_guard<std::mutex> lk(g_clk_mutex);
    g_clk_cv.notify_all();
}

void frame_thread() {
    Cpu* c = threads::make_service_cpu("AX frame", 0x20000);
    host::set_thread_name("AX frame");
    threads::set_service_core(0);  // the game's audio threads live on core 0
    auto next = std::chrono::steady_clock::now();
    const bool clocked = step_clocked();
    while (g_running) {
        if (clocked && !step_clock_take()) break;
        // pace frames by the device: run slightly faster/slower to keep ~40 ms queued
        double level = (double)(audio::buffered_frames() - audio::target_frames()) / audio::target_frames();
        double stretch = 1.0 + std::clamp(level * 0.05, -0.05, 0.05);
        next += std::chrono::microseconds((int64_t)(3000 * stretch / game_clock::rate()));
        threads::service_begin();  // a save state waits until the frame is done (voices, callbacks)
        keep_dsp_channels();
        {
            std::lock_guard<std::mutex> lk(g_ax_mutex);
            process_voices();
        }
        bool took = threads::ensure_core();  // callbacks run guest code
        update_output_mode();  // the game's faders: TV, or TV + GamePad (Off-TV Play)
        run_aux_callbacks(c);
        uint32_t cbs[64];
        {
            std::lock_guard<std::mutex> lk(g_ax_mutex);
            memcpy(cbs, g_app_frame_cb, sizeof cbs);
        }
        for (uint32_t cb : cbs)
            if (cb) guest_call(c, cb);
        store_aux_input();
        output_frame(c);
        if (took) threads::release_core();
        g_aux_frame = 1 - g_aux_frame;
        threads::service_end();
        if (clocked) {
            // the next AX frame runs once the game's audio threads have done what this one asked of them (refill a
            // stream's buffer, step the sequences), as with 3 ms between frames: run back to back, a frame's voices
            // read buffers not yet refilled and the recording clicked at every refill (~1.7 a second on the title)
            static uint64_t waits = 0, late = 0;
            ++waits;
            if (!threads::audio_idle_wait(5000) && (++late <= 5 || late % 1000 == 0))
                LOG("[ax] step clock: the game's audio threads still busy 5 ms after an AX frame (%llu of %llu)",
                    (unsigned long long)late, (unsigned long long)waits);
            step_clock_done();
            continue;
        }
        {
            // The game renders its audio on its own two threads, in 17.5 ms buffers that its final-mix callback plays;
            // it replays old audio if the next buffer is not ready (on a Wii U those threads always run in time). A
            // load spike that delays them, or this thread catching up after one, must not overtake them: wait. After a
            // timeout (something else is wrong) run freely for a few frames (#1142).
            static int skip = 0;
            static uint64_t late = 0;
            if (skip > 0) skip--;
            else if (!threads::audio_mix_wait(30000)) {
                skip = 10;
                if (++late <= 5 || late % 200 == 0)
                    LOG("[ax] game audio not ready after 30 ms (%llu times)", (unsigned long long)late);
            }
        }
        std::this_thread::sleep_until(next);
        auto now = std::chrono::steady_clock::now();
        if (now - next > std::chrono::milliseconds(30)) next = now;  // don't try to catch up after a stall
    }
}

Voice* voice(uint32_t vpb) {
    if (!g_vpb_base || vpb < g_vpb_base) return nullptr;
    uint32_t i = (vpb - g_vpb_base) / kVpbSize;
    return i < kMaxVoices ? &g_voices[i] : nullptr;
}

}  // namespace

// ---- save states: voices and the registered callbacks (the AX frame thread is idle meanwhile)
#include "../savestate.h"
void ax_ss_save(ss::Writer& w) {
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    w.u8(g_running);
    w.u32(g_vpb_base);
    w.u32(kMaxVoices);
    for (auto& v : g_voices) w.pod(v);
    w.pod(g_app_frame_cb);
    w.pod(g_final_mix_cb);
    w.pod(g_aux_cb);
    w.pod(g_aux_user);
    w.pod(g_aux_return);
    w.pod(g_upsample_stage);
    w.pod(G);
    w.u32((uint32_t)g_aux_frame);
    w.pod(g_drc);  // added later: states without it load with a silent GamePad mix
    w.u8(audio::channels()); // cached guest mixer modes must match the host session
}
bool ax_ss_check(ss::Reader r, std::string& why) {
    bool running = r.u8();
    uint32_t base = r.u32();
    if (running && !g_running) { why = "audio is not initialized yet"; return false; }
    if (running && base != g_vpb_base) { why = "audio voices live elsewhere in this session"; return false; }
    uint32_t voices = r.u32();
    if (voices > kMaxVoices) {
        why = "invalid audio voice count";
        return false;
    }
    r.bytes(nullptr, voices * sizeof(Voice) + sizeof(g_app_frame_cb) + sizeof(g_final_mix_cb) + sizeof(g_aux_cb) +
                         sizeof(g_aux_user) + sizeof(g_aux_return) + sizeof(g_upsample_stage) + sizeof(G) +
                         sizeof(uint32_t));
    if (!r.at_end())
        r.bytes(nullptr, sizeof(DrcState));
    int saved_channels = r.at_end() ? 2 : r.u8(); // legacy full states were always stereo
    if (!r.ok || !r.at_end() || (saved_channels != 2 && saved_channels != 6)) {
        why = "invalid audio state";
        return false;
    }
    if (saved_channels != audio::channels()) {
        why = std::string("Full save state uses ") + (saved_channels == 6 ? "Surround 5.1" : "Stereo") +
              " speakers. Restart with that setting, or load a normal save / portable state.";
        return false;
    }
    return true;
}
void ax_ss_load(ss::Reader& r) {
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    r.u8();
    r.u32();
    uint32_t n = r.u32();
    for (uint32_t i = 0; i < n && i < (uint32_t)kMaxVoices; i++) g_voices[i] = r.pod<Voice>();
    g_app_frame_cb[0] = 0;
    r.bytes(g_app_frame_cb, sizeof g_app_frame_cb);
    r.bytes(g_final_mix_cb, sizeof g_final_mix_cb);
    r.bytes(g_aux_cb, sizeof g_aux_cb);
    r.bytes(g_aux_user, sizeof g_aux_user);
    r.bytes(g_aux_return, sizeof g_aux_return);
    r.bytes(g_upsample_stage, sizeof g_upsample_stage);
    GuestBuffers g = r.pod<GuestBuffers>();
    if (G.tv48 && g.tv48 != G.tv48) LOG("[savestate] AX buffers moved (%08X -> %08X)", g.tv48, G.tv48);
    g_aux_frame = (int)r.u32() & 1;
    g_drc = DrcState{{}, {}, {}, {0x8000, 0x8000, 0x8000}};
    if (!r.at_end()) g_drc = r.pod<DrcState>();
    if (!r.at_end()) r.u8(); // mode was validated before restoring guest memory
    memset(g_up_hist, 0, sizeof g_up_hist);
    memset(g_drc_up_hist, 0, sizeof g_drc_up_hist);
    memset(g_post_hist, 0, sizeof g_post_hist);
    memset(g_src_old, 0, sizeof g_src_old);
    memset(g_gamepad_only_hist, 0, sizeof g_gamepad_only_hist);
    memset(g_gamepad_only, 0, sizeof g_gamepad_only);
    memset(g_drc_aux_idle, 0, sizeof g_drc_aux_idle);
    audio::flush();
}

HLE(snd_core, AXInit) {
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    if (g_running) return;
    g_vpb_base = mem::runtime_alloc(kVpbSize * kMaxVoices, 32);
    for (int i = 0; i < kMaxVoices; i++) {
        g_voices[i] = Voice{};
        memset(g_drc.mix[i], 0, sizeof g_drc.mix[i]);
        g_voices[i].vpb = g_vpb_base + i * kVpbSize;
        st32(g_voices[i].vpb + kVpbIndex, i);
    }
    init_buffers();
    audio::init();
    g_running = true;
    std::thread(frame_thread).detach();
    LOG("[ax] initialized, %d voices", kMaxVoices);
}
HLE(snd_core, AXQuit) { g_running = false; }
HLE(snd_core, AXUserBegin) {}
HLE(snd_core, AXUserEnd) {}
HLE(snd_core, AXUserIsProtected) { ret(c, 0); }
HLE(snd_core, AXInitProfile) {}
HLE(snd_core, AXGetSwapProfile) { ret(c, 0); }

HLE(snd_core, AXRegisterAppFrameCallback) {
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    for (uint32_t& cb : g_app_frame_cb)
        if (!cb) { cb = arg(c, 0); break; }
    ret(c, 0);
}
HLE(snd_core, AXDeregisterAppFrameCallback) {
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    for (uint32_t& cb : g_app_frame_cb)
        if (cb == arg(c, 0)) cb = 0;
    ret(c, 0);
}
HLE(snd_core, AXRegisterDeviceFinalMixCallback) {
    if (arg(c, 0) < 3) g_final_mix_cb[arg(c, 0)] = arg(c, 1);
    ret(c, 0);
}
HLE(snd_core, AXGetDeviceFinalMixCallback) {
    if (arg(c, 1)) st32(arg(c, 1), arg(c, 0) < 3 ? g_final_mix_cb[arg(c, 0)] : 0);
    ret(c, 0);
}
HLE(snd_core, AXRegisterAuxCallback) {
    // (device, deviceIndex, auxBus, func, userParam); the TV's and the first GamePad's buses are mixed
    uint32_t dev = arg(c, 0), idx = arg(c, 1), bus = arg(c, 2);
    LOG("[ax] aux callback: device %u index %u bus %u func %08X", dev, idx, bus, arg(c, 3));
    if (bus >= kAuxBuses) { ret(c, (uint32_t)-5); return; }
    if (dev == 0) {
        g_aux_cb[bus] = arg(c, 3);
        g_aux_user[bus] = arg(c, 4);
    } else if (dev == 1 && idx == 0) {
        std::lock_guard<std::mutex> lk(g_ax_mutex);
        g_drc.aux_cb[bus] = arg(c, 3);
        g_drc.aux_user[bus] = arg(c, 4);
        g_drc_aux_idle[bus] = 0;
    }
    ret(c, 0);
}
HLE(snd_core, AXSetAuxReturnVolume) {
    // (device, deviceIndex, auxBus, volume)
    if (arg(c, 2) < kAuxBuses) {
        if (arg(c, 0) == 0) g_aux_return[arg(c, 2)] = (uint16_t)arg(c, 3);
        else if (arg(c, 0) == 1 && arg(c, 1) == 0) g_drc.aux_return[arg(c, 2)] = (uint16_t)arg(c, 3);
    }
    ret(c, 0);
}
HLE(snd_core, AXGetDeviceMode) {
    audio::init(); // capability negotiation must precede the game's mode queries
    const uint32_t mode = arg(c, 0) == 0 && audio::channels() == 6 ? 3 : 0; // AX_MODE_6CH / STEREO
    if (arg(c, 1))
        st32(arg(c, 1), mode);
    if (getenv("WWHD_AUDIO_MODE_TRACE"))
        LOG("[ax] device %u mode %u caller %08x", arg(c, 0), mode, c->lr);
    ret(c, 0);
}
HLE(snd_core, AXSetDeviceUpsampleStage) {
    if (arg(c, 0) < 3) g_upsample_stage[arg(c, 0)] = arg(c, 1);
    ret(c, 0);
}
HLE(snd_core, AXSetDeviceLinearUpsampler) { ret(c, 0); }
HLE(snd_core, AXSetDeviceCompressor) { ret(c, 0); }
HLE(snd_core, AXSetDefaultMixerSelect) {}
HLE(snd_core, AXSetDRCVSMode) { ret(c, 0); }
HLE(snd_core, AXSetDRCVSLC) { ret(c, 0); }
HLE(snd_core, AXSetDRCVSSpeakerPosition) { ret(c, 0); }
HLE(snd_core, AXSetDRCVSSurroundDepth) { ret(c, 0); }
HLE(snd_core, AXSetDRCVSDownmixBalance) { ret(c, 0); }
HLE(snd_core, AXSetDRCVSSurroundLevelGain) { ret(c, 0); }
HLE(snd_core, AXSetDRCVSOutputGain) { ret(c, 0); }
HLE(snd_core, DRCVS_SetOutputMode) { ret(c, 0); }
HLE(snd_core, DRCVS_Process) { ret(c, 0); }
HLE(snd_core, AXRmtGetSamplesLeft) { ret(c, 0); }
HLE(snd_core, AXRmtGetSamples) { ret(c, 0); }
HLE(snd_core, AXRmtAdvancePtr) { ret(c, 0); }

// sound trace window, started by the capture key (input thread) and read by AX calls
static std::mutex g_sound_trace_mutex;
static FILE* g_sound_trace = nullptr;
static uint64_t g_sound_trace_end = 0;
static FILE* sound_trace_file() {  // g_ax_mutex held
    std::lock_guard<std::mutex> lk(g_sound_trace_mutex);
    if (g_sound_trace && timebase::now() > g_sound_trace_end) {
        fclose(g_sound_trace);
        g_sound_trace = nullptr;
        LOG("[ax] sound trace written");
    }
    return g_sound_trace;
}
namespace ax {
// WWHD_TEST_ORIGIN_RESEED (savestate.cpp test_origin_reseed): the accumulator's phase at the scenario origin, the same in
// every run (released frames still pending stay released)
void step_clock_origin() {
    if (!step_clocked()) return;
    std::lock_guard<std::mutex> lk(g_clk_mutex);
    g_clk_ninths = 0;
    LOG("[ax] step clock: phase reset at the scenario origin");
}
void step_clock_release() {
    if (!step_clocked() || !g_running) return;
    std::unique_lock<std::mutex> lk(g_clk_mutex);
    g_clk_started = true;
    g_clk_last = std::chrono::steady_clock::now();
    g_clk_ninths += 100;
    g_clk_budget += g_clk_ninths / 9;
    g_clk_ninths %= 9;
    g_clk_cv.notify_all();
    if (!g_clk_cv.wait_for(lk, std::chrono::milliseconds(200), [] { return g_clk_budget <= 0 || !g_running; })) {
        if (g_clk_timeouts++ < 5) LOG("[ax] step clock: the frame's AX frames not done within 200 ms (%lld left)", (long long)g_clk_budget);
    }
}
void start_sound_trace(const char* path, double seconds) {
    std::lock_guard<std::mutex> lk(g_sound_trace_mutex);
    if (g_sound_trace) fclose(g_sound_trace);
    g_sound_trace = fopen(path, "w");
    g_sound_trace_end = timebase::now() + (uint64_t)(seconds * timebase::kTicksPerSec);
    if (g_sound_trace) {
        fprintf(g_sound_trace, "# voice starts for %.0f s (time, frame phase, voice, sample data, guest call chain)\n", seconds);
        fflush(g_sound_trace);
    }
    LOG("[ax] recording sound activity to %s", path);
}
}  // namespace ax

// one line per voice start while the sound trace runs: time, frame phase, voice, sample data, call chain
static void trace_voice_start(Cpu* c, uint32_t voice_addr, uint32_t samples) {
    FILE* f = sound_trace_file();
    if (!f) return;
    char buf[400];
    int n = snprintf(buf, sizeof buf, "%10.3f ms  %-10s voice %08X samples %08X  lr=%08X",
                     timebase::now() * 1000.0 / timebase::kTicksPerSec, interp::phase_name(), voice_addr, samples, c->lr);
    for (uint32_t sp = c->r[1], i = 0; i < 9 && sp; i++) {
        uint32_t prev = ld32(sp);
        if (!prev || prev <= sp) break;
        n += snprintf(buf + n, sizeof buf - n, " <- %08X", ld32(prev + 4));
        sp = prev;
    }
    fprintf(f, "%s\n", buf);
    fflush(f);
}

// debug: WWHD_AX_STATS=1 logs calls per second of the voice API every 5 s
enum { kAxStatCount = 15 };
static const char* kAxStatNames[kAxStatCount] = {"AXAcquireVoiceEx", "AXFreeVoice", "AXSetVoiceState", "AXSetVoiceOffsets", "AXSetVoiceLoop", "AXSetVoiceEndOffsetEx", "AXSetVoiceLoopOffsetEx", "AXSetVoiceSrcRatio", "AXSetVoiceSrc", "AXSetVoiceVe", "AXSetVoiceDeviceMix", "AXSetVoiceAdpcm", "AXSetVoiceAdpcmLoop", "AXSetVoiceType", "AXSetVoicePriority"};
static std::atomic<uint32_t> g_ax_stats[kAxStatCount];
static void ax_stat(int i) {
    static const bool on = getenv("WWHD_AX_STATS") != nullptr;
    if (!on) return;
    g_ax_stats[i]++;
    static std::atomic<uint64_t> t0{timebase::now()};
    uint64_t t = timebase::now(), s0 = t0.load();
    if (t - s0 > 5 * timebase::kTicksPerSec && t0.compare_exchange_strong(s0, t)) {
        char buf[600];
        int n = snprintf(buf, sizeof buf, "[ax] calls/s (%s):", interp::phase_name());
        for (int k = 0; k < kAxStatCount; k++) {
            uint32_t v = g_ax_stats[k].exchange(0);
            if (v) n += snprintf(buf + n, sizeof buf - n, " %s=%.1f", kAxStatNames[k] + 2, v * (double)timebase::kTicksPerSec / (double)(t - s0));
        }
        LOG("%s", buf);
    }
}

// test aid: WWHD_SOUND_TRACE=file records voice starts for the first 60 s after the first voice
static void sound_trace_env() {
    static bool done = false;
    if (done) return;
    done = true;
    if (const char* e = getenv("WWHD_SOUND_TRACE")) ax::start_sound_trace(e, 60.0);
}

HLE(snd_core, AXAcquireVoiceEx) {
    ax_stat(0);
    sound_trace_env();
    {
        // debug: WWHD_VOICE_RATE=1 logs voice acquisitions per second every 5 s
        static const bool rate = getenv("WWHD_VOICE_RATE") != nullptr;
        if (rate) {
            static uint64_t n = 0, t0 = timebase::now();
            n++;
            uint64_t t = timebase::now();
            if (t - t0 > 5 * timebase::kTicksPerSec) {
                LOG("[ax] %.1f voices/s (%s)", n * (double)timebase::kTicksPerSec / (double)(t - t0), interp::phase_name());
                n = 0;
                t0 = t;
            }
        }
        // debug: WWHD_TRACE_VOICE=n logs voice acquisitions with the frame phase (frame interpolation)
        static int trace = getenv("WWHD_TRACE_VOICE") ? atoi(getenv("WWHD_TRACE_VOICE")) : 0;
        if (trace > 0) {
            trace--;
            char buf[256];
            int n = snprintf(buf, sizeof buf, "[ax] acquire voice (%s) lr=%08X", interp::phase_name(), c->lr);
            for (uint32_t sp = c->r[1], i = 0; i < 7 && sp; i++) {
                uint32_t prev = ld32(sp);
                if (!prev || prev <= sp) break;
                n += snprintf(buf + n, sizeof buf - n, " <- %08X", ld32(prev + 4));
                sp = prev;
            }
            LOG("%s", buf);
        }
    }
    // (priority, callbackEx, userParam)
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    for (Voice& v : g_voices) {
        if (v.acquired) continue;
        uint32_t vpb = v.vpb;
        v = Voice{};
        memset(g_drc.mix[&v - g_voices], 0, sizeof g_drc.mix[0]);
        memset(g_src_old[&v - g_voices], 0, sizeof g_src_old[0]);
        v.vpb = vpb;
        v.acquired = true;
        st32(vpb + kVpbState, 0);
        st32(vpb + kVpbPriority, arg(c, 0));
        st32(vpb + kVpbCallback, 0);
        st32(vpb + kVpbCallbackEx, arg(c, 1));
        st32(vpb + kVpbUser, arg(c, 2));
        ret(c, vpb);
        return;
    }
    LOG("[ax] out of voices");
    ret(c, 0);
}
HLE(snd_core, AXFreeVoice) {
    ax_stat(1);
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    if (Voice* v = voice(arg(c, 0))) {
        v->acquired = false;
        v->state = 0;
        st32(v->vpb + kVpbState, 0);
    }
}
HLE(snd_core, AXSetVoiceState) {
    ax_stat(2);
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    if (Voice* v = voice(arg(c, 0))) {
        if (v->state != 1 && (arg(c, 1) & 0xFFFF) == 1) {
            if (v->type == 0) g_sfx_started++;
            trace_voice_start(c, arg(c, 0), v->samples);
        }
        v->state = arg(c, 1) & 0xFFFF;
        st32(v->vpb + kVpbState, v->state);
    }
}
HLE(snd_core, AXSetVoiceType) {
    ax_stat(13);
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    if (Voice* v = voice(arg(c, 0))) v->type = (uint16_t)arg(c, 1);
}
HLE(snd_core, AXSetVoiceOffsets) {
    ax_stat(3);
    // AXPBOFFSET: +0 format, +2 loop, +4 loopOffset, +8 endOffset, +C currentOffset, +10 samples (relative to samples)
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    Voice* v = voice(arg(c, 0));
    uint32_t o = arg(c, 1);
    if (!v) return;
    v->format = ld16(o);
    v->loop = ld16(o + 2);
    v->samples = ld32(o + 0x10);
    trace_voice_start(c, arg(c, 0), v->samples);  // new sample data on a voice = a (re)started sound
    uint32_t b = base_units(v->format, v->samples);
    v->loop_abs = b + ld32(o + 4);
    v->end_abs = b + ld32(o + 8);
    v->cur_abs = b + ld32(o + 0xC);
    write_offsets(*v);
}
HLE(snd_core, AXGetVoiceOffsets) {
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    Voice* v = voice(arg(c, 0));
    uint32_t o = arg(c, 1);
    if (!v) return;
    uint32_t b = base_units(v->format, v->samples);
    st16(o, v->format);
    st16(o + 2, v->loop);
    st32(o + 4, v->loop_abs - b);
    st32(o + 8, v->end_abs - b);
    st32(o + 0xC, v->cur_abs - b);
    st32(o + 0x10, v->samples);
}
HLE(snd_core, AXSetVoiceLoop) {
    ax_stat(4);
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    if (Voice* v = voice(arg(c, 0))) { v->loop = (uint16_t)arg(c, 1); write_offsets(*v); }
}
// "Ex" offsets are relative to a new sample base
HLE(snd_core, AXSetVoiceEndOffsetEx) {
    ax_stat(5);
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    if (Voice* v = voice(arg(c, 0))) {
        v->samples = arg(c, 2);
        v->end_abs = base_units(v->format, v->samples) + arg(c, 1);
        write_offsets(*v);
    }
}
HLE(snd_core, AXSetVoiceLoopOffsetEx) {
    ax_stat(6);
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    if (Voice* v = voice(arg(c, 0))) {
        v->samples = arg(c, 2);
        v->loop_abs = base_units(v->format, v->samples) + arg(c, 1);
        write_offsets(*v);
    }
}
HLE(snd_core, AXGetVoiceCurrentOffsetEx) {
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    Voice* v = voice(arg(c, 0));
    ret(c, v ? v->cur_abs - base_units(v->format, arg(c, 1)) : 0);
}
HLE(snd_core, AXGetVoiceLoopCount) {
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    Voice* v = voice(arg(c, 0));
    ret(c, v ? v->loop_count : 0);
}
HLE(snd_core, AXSetVoiceSrcRatio) {
    ax_stat(7);
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    if (Voice* v = voice(arg(c, 0))) {
        double r = c->f[1].ps0 * 65536.0;
        v->ratio = (uint32_t)std::clamp(r, 0.0, (double)0x80000);
    }
    ret(c, 0);
}
HLE(snd_core, AXSetVoiceSrc) {
    ax_stat(8);
    // AXPBSRC: +0 ratioHi, +2 ratioLo, +4 currentFrac, +6 history[4]
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    uint32_t s = arg(c, 1);
    if (Voice* v = voice(arg(c, 0))) {
        v->ratio = (uint32_t)ld16(s) << 16 | ld16(s + 2);
        v->frac = ld16(s + 4);
        v->prev = (int16_t)ld16(s + 6);
        v->cur = (int16_t)ld16(s + 8);
        memset(g_src_old[v - g_voices], 0, sizeof g_src_old[0]);
    }
}
HLE(snd_core, AXSetVoiceSrcType) {
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    if (Voice* v = voice(arg(c, 0))) {
        uint32_t t = arg(c, 1);
        // AX_SRC_TYPE_NONE 0, LINEAR 1, 4TAP_8K 2, 4TAP_12K 3, 4TAP_16K 4 (the game sets 3 and 4)
        v->filter = t == 0 ? FILTER_NONE : t == 1 ? FILTER_LINEAR : t == 2 ? FILTER_TAP_12 : t == 3 ? FILTER_TAP_34 : FILTER_TAP;
        static uint32_t seen = 0;
        if (t < 32 && !(seen & (1u << t))) {
            seen |= 1u << t;
            LOG("[ax] voice SRC type %u first set (lr %08X)", t, c->lr);
        }
    }
}
HLE(snd_core, AXSetVoiceVe) {
    ax_stat(9);
    // AXPBVE: +0 currentVolume u16, +2 currentDelta s16
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    if (Voice* v = voice(arg(c, 0))) {
        v->ve_vol = ld16(arg(c, 1));
        v->ve_delta = (int16_t)ld16(arg(c, 1) + 2);
    }
}
HLE(snd_core, AXSetVoiceDeviceMix) {
    ax_stat(10);
    // (vpb, device, deviceIndex, AXCHMIX* mix): per channel, 4 buses of {vol u16, delta s16}
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    Voice* v = voice(arg(c, 0));
    uint32_t dev = arg(c, 1), idx = arg(c, 2), mix = arg(c, 3);
    if (!v || !mix) { ret(c, (uint32_t)-3); return; }
    if (dev == 0 && idx == 0)
        for (int ch = 0; ch < kTvChannels; ch++)
            for (int b = 0; b < kBuses; b++) {
                uint32_t e = mix + 4 * (ch * kBuses + b);
                v->tv[ch][b].vol = ld16(e);
                v->tv[ch][b].delta = (int16_t)ld16(e + 2);
            }
    // GamePad: the game sets it for every voice (NW4F, 028A710C) and moves all sound here in
    // Off-TV Play; the second GamePad (idx 1) is not mixed
    if (dev == 1 && idx == 0)
        for (int ch = 0; ch < kDrcChannels; ch++)
            for (int b = 0; b < kBuses; b++) {
                uint32_t e = mix + 4 * (ch * kBuses + b);
                g_drc.mix[v - g_voices][ch][b].vol = ld16(e);
                g_drc.mix[v - g_voices][ch][b].delta = (int16_t)ld16(e + 2);
            }
    ret(c, 0);
}
HLE(snd_core, AXSetVoiceAdpcm) {
    ax_stat(11);
    // AXPBADPCM: a[16], gain, pred_scale, yn1, yn2
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    uint32_t a = arg(c, 1);
    if (Voice* v = voice(arg(c, 0))) {
        for (int i = 0; i < 16; i++) v->coef[i] = (int16_t)ld16(a + 2 * i);
        v->scale = ld16(a + 0x22);
        v->yn1 = (int16_t)ld16(a + 0x24);
        v->yn2 = (int16_t)ld16(a + 0x26);
    }
}
HLE(snd_core, AXSetVoiceAdpcmLoop) {
    ax_stat(12);
    // AXPBADPCMLOOP: loop_pred_scale, loop_yn1, loop_yn2
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    uint32_t a = arg(c, 1);
    if (Voice* v = voice(arg(c, 0))) {
        v->loop_scale = ld16(a);
        v->loop_yn1 = (int16_t)ld16(a + 2);
        v->loop_yn2 = (int16_t)ld16(a + 4);
    }
}
HLE(snd_core, AXSetVoiceLpf) {
    // AXPBLPF: on, yn1, a0, b0
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    uint32_t p = arg(c, 1);
    if (Voice* v = voice(arg(c, 0))) {
        v->lpf_on = ld16(p);
        v->lpf_yn1 = (int16_t)ld16(p + 2);
        v->lpf_a0 = (int16_t)ld16(p + 4);
        v->lpf_b0 = (int16_t)ld16(p + 6);
    }
}
HLE(snd_core, AXSetVoiceLpfCoefs) {
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    if (Voice* v = voice(arg(c, 0))) {
        v->lpf_a0 = (int16_t)arg(c, 1);
        v->lpf_b0 = (int16_t)arg(c, 2);
    }
}
HLE(snd_core, AXSetVoiceBiquad) {
    // AXPBBIQUAD: on, xn1, xn2, yn1, yn2, b0, b1, b2, a1, a2
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    uint32_t p = arg(c, 1);
    if (Voice* v = voice(arg(c, 0))) {
        v->bq_on = ld16(p);
        v->bq_xn1 = (int16_t)ld16(p + 2);
        v->bq_xn2 = (int16_t)ld16(p + 4);
        v->bq_yn1 = (int16_t)ld16(p + 6);
        v->bq_yn2 = (int16_t)ld16(p + 8);
        v->bq_b0 = (int16_t)ld16(p + 0xA);
        v->bq_b1 = (int16_t)ld16(p + 0xC);
        v->bq_b2 = (int16_t)ld16(p + 0xE);
        v->bq_a1 = (int16_t)ld16(p + 0x10);
        v->bq_a2 = (int16_t)ld16(p + 0x12);
    }
}
HLE(snd_core, AXSetVoiceBiquadCoefs) {
    std::lock_guard<std::mutex> lk(g_ax_mutex);
    if (Voice* v = voice(arg(c, 0))) {
        v->bq_b0 = (int16_t)arg(c, 1);
        v->bq_b1 = (int16_t)arg(c, 2);
        v->bq_b2 = (int16_t)arg(c, 3);
        v->bq_a1 = (int16_t)arg(c, 4);
        v->bq_a2 = (int16_t)arg(c, 5);
    }
}
HLE(snd_core, AXComputeLpfCoefs) {
    // (freq, u16* a0, u16* b0)
    float t1 = cosf((float)arg(c, 0) / 32000.0f * 6.2831855f);
    float t2 = 2.0f - t1;
    t1 = -((sqrtf(t2 * t2 - 1.0f) - t2) * 32768.0f);
    uint16_t r = (uint16_t)t1;
    st16(arg(c, 1), 0x7FFF - r);
    st16(arg(c, 2), r);
}
// the remote speaker and voice priorities don't affect the output
HLE(snd_core, AXSetVoicePriority) {
    ax_stat(14);}
HLE(snd_core, AXSetVoiceMixerSelect) { ret(c, 0); }
HLE(snd_core, AXSetVoiceRmtOn) {}
HLE(snd_core, AXSetVoiceRmtIIR) {}
HLE(snd_core, AXSetVoiceRmtIIRCoefs) {}
HLE(snd_core, AXDecodeAdpcmData) { LOG("[ax] AXDecodeAdpcmData called (not implemented)"); }
