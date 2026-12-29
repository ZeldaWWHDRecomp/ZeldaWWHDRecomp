// SPDX-License-Identifier: MPL-2.0
// defeat_enemies (editor_game.cpp strike): how tall the light arrow's hit cylinder stands over an enemy. A player's arrow
// flies to the enemy's lock-on point (fopAc_ac_c attention_info.position); some take a light arrow only there (d_a_am:
// the Armos's eye, 330 up, its eye sphere r 60). The cylinder stands from below the enemy's feet up past that point,
// at least the arrow's own 280 and at most 1500 (a lock-on point far above is not the enemy's body).
#pragma once
#include <algorithm>
#include <cmath>

namespace strike_reach {
inline constexpr float kArrowHeight = 280.f, kAbove = 80.f, kMaxHeight = 1500.f;
// `lockon_above_bottom`: the lock-on point's height over the cylinder's bottom
inline float strike_height(float lockon_above_bottom) {
    if (!std::isfinite(lockon_above_bottom)) return kArrowHeight;
    return std::clamp(lockon_above_bottom + kAbove, kArrowHeight, kMaxHeight);
}
}  // namespace strike_reach
