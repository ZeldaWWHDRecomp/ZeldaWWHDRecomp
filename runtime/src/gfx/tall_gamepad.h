// Tall secondary GamePad display mode (tall_gamepad.h)
//
// Adapts the Wii U GamePad (854x480, 16:9) to tall ~31:27 secondary displays
// such as the AYN Thor (1240x1080 or 620x540) with no letterboxing and no
// stretching (circles stay circles):
//
//   ky = (16/9) / (w/h) = (16*h) / (9*w)   (for 31:27, ky = 48/31 ~= 1.5484)
//
// The DRC projection Y rows are divided by ky, expanding the visible layout
// canvas vertically from 720 to 720*ky units (1114.8 at 31:27). When the 854x480
// target fills the 31:27 window, the vertical expansion cancels the compression.
//
// Hand-tuned layout rules in aspect_panes.h target the 31:27 aspect class
// (ky in [1.45, 1.65]); 16:10, 4:3, portrait and 16:9 displays stay on the
// standard 16:9 presentation so their menus are never shifted off-screen.
// Off-TV Play and swapped Android dual displays also fall back to 16:9.
//
// Two sources configure the display aspect:
//   1. WWHD_DRC_SIZE=WxH (desktop testing / explicit override; "0" or any
//      outside-range size forces ky = 1.0 and overrides runtime detection).
//   2. set_runtime_drc_size(w, h) from the Android secondary display surface.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace tall_gamepad {

// Aspect-ratio gate around 31:27 (ky = 48/31 ~= 1.5484): wide enough to cover
// 31:27 panels and nearby tall handheld screens while excluding 16:10 (1.11),
// 3:2 (1.19), 4:3 (1.33) and portrait phones (> 1.65).
inline constexpr float kMinVertKy = 1.45f;
inline constexpr float kMaxVertKy = 1.65f;

inline float compute_vert_ky(uint32_t w, uint32_t h) {
    if (w == 0 || h == 0) return 1.0f;
    const float ky = (16.0f * float(h)) / (9.0f * float(w));
    return (ky >= kMinVertKy && ky <= kMaxVertKy) ? ky : 1.0f;
}

inline std::atomic<float>& runtime_ky_slot() {
    static std::atomic<float> value{1.0f};
    return value;
}

// User preference (Settings > Picture > GamePad screen > Native tall GamePad layout (31:27)).
inline std::atomic<bool>& enabled_slot() {
    static std::atomic<bool> value{true};
    return value;
}
inline bool enabled() { return enabled_slot().load(std::memory_order_relaxed); }
inline void set_enabled(bool on) { enabled_slot().store(on, std::memory_order_relaxed); }

// Off-TV Play state (published by display_modes.cpp from GamePadUiState): while playing
// Off-TV, the GamePad carries the 16:9 3D scene and HUD and must stay 1:1 letterboxed.
inline std::atomic<bool>& drc_off_tv_slot() {
    static std::atomic<bool> value{false};
    return value;
}
inline bool drc_off_tv() { return drc_off_tv_slot().load(std::memory_order_relaxed); }
inline void set_drc_off_tv(bool off_tv) { drc_off_tv_slot().store(off_tv, std::memory_order_relaxed); }

// Android dual-display swap state: when swapped, the GamePad picture moves to the 16:9
// primary screen, so 31:27 DRC rules must stay inactive.
inline std::atomic<bool>& drc_swapped_slot() {
    static std::atomic<bool> value{false};
    return value;
}
inline bool drc_swapped() { return drc_swapped_slot().load(std::memory_order_relaxed); }
inline void set_drc_swapped(bool swapped) { drc_swapped_slot().store(swapped, std::memory_order_relaxed); }

inline float env_override_ky(bool& has_override) {
    static int state = -1;  // -1 unparsed, 0 no env var, 1 override active
    static float cached = 1.0f;
    if (state < 0) {
        const char* s = std::getenv("WWHD_DRC_SIZE");
        if (!s || !*s) {
            state = 0;
            cached = 1.0f;
        } else {
            state = 1;
            int sw = 0, sh = 0;
            if (std::sscanf(s, "%dx%d", &sw, &sh) == 2 && sw > 0 && sh > 0) {
                cached = compute_vert_ky(uint32_t(sw), uint32_t(sh));
                if (cached != 1.0f)
                    std::fprintf(stderr,
                                 "[tall-gamepad] DRC aspect %dx%d (env): ky=%.4f (Vert+; 1:1 elements preserved)\n",
                                 sw, sh, cached);
            } else {
                cached = 1.0f;
            }
        }
    }
    has_override = (state == 1);
    return cached;
}

// Update the DRC aspect factor from the live secondary display dimensions (Android).
// Ignored for effective calculation when WWHD_DRC_SIZE is explicitly set.
inline void set_runtime_drc_size(uint32_t w, uint32_t h) {
    const float next = compute_vert_ky(w, h);
    const float prev = runtime_ky_slot().exchange(next, std::memory_order_relaxed);
    if (std::fabs(next - prev) > 0.005f) {
        if (next != 1.0f)
            std::fprintf(stderr,
                         "[tall-gamepad] DRC aspect %ux%u (runtime): ky=%.4f (Vert+; 1:1 elements preserved)\n",
                         w, h, next);
        else
            std::fprintf(stderr, "[tall-gamepad] DRC runtime aspect reset to standard (ky=1.0000)\n");
    }
}

// Raw configured/detected Vert+ factor (ignoring the user toggle and Off-TV / swap state).
inline float raw_drc_ky() {
    bool has_override = false;
    const float env_ky = env_override_ky(has_override);
    return has_override ? env_ky : runtime_ky_slot().load(std::memory_order_relaxed);
}

// True when a 31:27-class GamePad screen is present and the option is enabled, so
// display_read_gamepad_ui() should keep tracking Off-TV transitions (entering AND leaving).
inline bool wants_gamepad_ui_state() {
    return enabled() && !drc_swapped() && raw_drc_ky() != 1.0f;
}

// Effective DRC projection Y factor (1.0 when disabled, Off-TV, swapped, or non-31:27).
inline float drc_ky() {
    if (!enabled() || drc_off_tv() || drc_swapped()) return 1.0f;
    return raw_drc_ky();
}

// True when the native 31:27 Vert+ DRC layout mode is actively applied this frame.
inline bool active() { return drc_ky() != 1.0f; }

// Whether the current GamePad frame drew at least one nw::lyt layout with Vert+ projection.
// When false (Title screen, intro, cutscenes), the DRC is a 16:9 copy of the TV picture
// and stays letterboxed 1:1 instead of stretching vertically.
inline std::atomic<bool>& drc_has_layout_slot() {
    static std::atomic<bool> value{true};
    return value;
}
inline void set_drc_has_layout(bool has_layout) {
    drc_has_layout_slot().store(has_layout, std::memory_order_relaxed);
}
inline bool drc_has_layout() {
    return drc_has_layout_slot().load(std::memory_order_relaxed);
}
inline bool fill_drc_viewport() {
    return active() && drc_has_layout();
}

// Progress toward the reference 31:27 aspect (0 at 16:9, 1 at 31:27).
inline float vert_progress(float ky) {
    constexpr float kRefKy = 48.0f / 31.0f;
    return std::clamp((ky - 1.0f) / (kRefKy - 1.0f), 0.0f, 1.5f);
}

// Is (w,h) a DRC-sized render target (854x480 or its integer halves)?
inline bool is_drc_target(uint32_t w, uint32_t h) {
    for (uint32_t dw = 854, dh = 480; dw >= 32; dw >>= 1, dh >>= 1)
        if ((w == dw || w == dw + 1) && h == dh) return true;
    return false;
}

// Is (w,h) a TV-sized 16:9 render target? Mirrors the renderer's "screen shaped" test
// while excluding the DRC, so shared roots drawn to both screens stay classified as TV
// even when the TV aspect is 16:9.
inline bool is_tv_target(uint32_t w, uint32_t h) {
    if (w < 32 || is_drc_target(w, h)) return false;
    const float r = float(w) * 9.0f / (float(h) * 16.0f);
    return r > 0.97f && r < 1.03f;
}

// Aspect factors for the current target when native tall DRC mode is active on a DRC target.
inline bool target_factors(uint32_t w, uint32_t h, float& kx, float& ky) {
    if (active() && is_drc_target(w, h)) {
        kx = 1.0f;
        ky = drc_ky();
        return true;
    }
    kx = 1.0f;
    ky = 1.0f;
    return false;
}

}  // namespace tall_gamepad
