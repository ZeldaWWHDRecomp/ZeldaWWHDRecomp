// SPDX-License-Identifier: MPL-2.0
// Before the game's screen fade each drawn frame (mDoGph_calcFade, interp.cpp hook_025F06A8), also through a stage's
// loading, when no play step runs: a mod scene's coloured curtain holds the fade there (story_scenes.cpp).
#pragma once

namespace fade_hold {
inline void (*before_calc)() = nullptr;
}
