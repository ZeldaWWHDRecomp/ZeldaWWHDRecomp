// The internal resolution a device can draw: the screen's targets (1280x720 guest pixels, kx / ky times as
// wide / tall at another aspect ratio) must fit its largest image. The presets do on a 16384 device (6x at
// 32:9 is 15360 wide); wider custom aspects, or 5x and 6x on an 8192 device, may not.
#pragma once
#include <algorithm>
#include <cstdint>

namespace gfx {

constexpr float kMaxResScale = 6.0f;  // 7680x4320

// `scale`, or the largest factor that fits (never below 1); limit 0: not known, no change
inline float fit_res_scale(float scale, float kx, float ky, uint32_t limit) {
    if (!limit) return scale;
    const float most = std::min(float(limit) / (1280.0f * kx), float(limit) / (720.0f * ky));
    return std::max(1.0f, std::min(scale, most));
}

}  // namespace gfx
