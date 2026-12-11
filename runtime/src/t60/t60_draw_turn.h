// True 60 camera draw (t60_draw.cpp camera, part 4, #1038): the lead orbit direction of a turned camera on an earlier
// step's pass, continued evenly from its two newest frame ends. No guest memory here (runtime/tools/t60_test.cpp tests it).
#pragma once
#include <cmath>

#include "interp_camera.h"
#include "t60/t60_draw_hist.h"

namespace t60::draw::turn {
// the orbit direction (unit eye - centre) of `s`; false: eye on the centre
inline bool orbit_dir(const interp::camera::CamState& s, float* u) {
    float l = 0.0f;
    for (int i = 0; i < 3; i++) u[i] = s.eye[i] - s.center[i], l += u[i] * u[i];
    l = std::sqrt(l);
    if (l < 1e-3f) return false;
    for (int i = 0; i < 3; i++) u[i] /= l;
    return true;
}
// Part 4: the newest step `tn` (an earlier step: no frame end) drawn evenly: the orbit direction of the newest frame end
// before it, turned on by (tn - its time) of the turn between the frame end before that and it (yaw and pitch around
// the vertical, each continued linearly). out: the newest frame end with that direction (only its direction is read).
// False: no two consecutive frame ends kept, or a cut between them (the newest step is then taken as it is). Steps: a
// hist deque whose states have the camera as `.s`
template <class Steps>
bool turn_even_newest(const Steps& steps, double tn, interp::camera::CamState& out) {
    int il = -1;
    for (int i = (int)steps.size() - 1; i >= 0; i--)
        if (steps[i].first <= tn + hist::kEps && std::fabs(steps[i].first - std::round(steps[i].first)) <= hist::kEps) {
            il = i;
            break;
        }
    if (il <= 0 || std::fabs(steps[il - 1].first - (steps[il].first - 1.0)) > hist::kEps) return false;
    const interp::camera::CamState& sl = steps[il].second.s;
    const interp::camera::CamState& sp = steps[il - 1].second.s;
    float last = 1e30f;
    if (interp::camera::cam_snap(sp, sl, last)) return false;
    float dl[3], dp[3];
    if (!orbit_dir(sl, dl) || !orbit_dir(sp, dp)) return false;
    // (the orbit's angles around the vertical: the game's camera turns by its yaw and pitch, cSAngle; a great circle
    // through two directions of the same pitch leaves that pitch's circle once extrapolated)
    const float yl = std::atan2(dl[0], dl[2]), yp = std::atan2(dp[0], dp[2]);
    const float pl = std::asin(std::fmax(-1.0f, std::fmin(1.0f, dl[1]))), pp = std::asin(std::fmax(-1.0f, std::fmin(1.0f, dp[1])));
    float dy = yl - yp;
    if (dy > (float)M_PI) dy -= 2.0f * (float)M_PI;
    if (dy < -(float)M_PI) dy += 2.0f * (float)M_PI;
    const float k = (float)(tn - steps[il].first), y = yl + k * dy, pt = pl + k * (pl - pp);
    // (at the frame end's own distance: the world's coordinates reach 1e5 and more, a unit offset would lose the angle
    // to the float's precision)
    const float l = interp::camera::dist(sl.eye, sl.center);
    out = sl;
    out.eye[0] = sl.center[0] + l * std::cos(pt) * std::sin(y);
    out.eye[1] = sl.center[1] + l * std::sin(pt);
    out.eye[2] = sl.center[2] + l * std::cos(pt) * std::cos(y);
    return true;
}
}  // namespace t60::draw::turn
