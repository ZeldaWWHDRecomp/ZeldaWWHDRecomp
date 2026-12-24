// SPDX-License-Identifier: MPL-2.0
// What the player sees while a cutscene is skipped: a fade to black, and from two seconds on the scene racing by. The
// painted frames are blended into one running picture, so a hard cut of the scene melts instead of flashing.
#pragma once
#include <algorithm>
#include <cmath>

namespace mods::cutrace {
constexpr double kFadeSeconds = 0.25;       // seconds of each fade
constexpr double kBlackUntil = 2.0;  // a skip shorter than this shows none of the scene
constexpr double kBlend = 0.35;      // the running picture's time constant in seconds

inline double ramp(double t) { return std::clamp(t / kFadeSeconds, 0.0, 1.0); }

// how black the picture is, 0..1. since_begin: seconds since the skip began; since_end: since it ended, negative while
// it runs
inline double cover(double since_begin, double since_end) {
    const double at = since_end < 0 ? since_begin : since_begin - since_end;
    const double running = at < kBlackUntil ? ramp(at) : 1 - ramp(at - kBlackUntil);
    return since_end < 0 ? running : running * (1 - ramp(since_end));
}

// is the running picture shown (else the game's own)?
inline bool blends(double since_begin, double since_end) { return since_end < 0 && since_begin >= kFadeSeconds; }

// a new frame's share of the running picture, seconds after the one before it
inline double share(double since_last) { return 1 - std::exp(-std::max(since_last, 0.0) / kBlend); }
}  // namespace mods::cutrace
