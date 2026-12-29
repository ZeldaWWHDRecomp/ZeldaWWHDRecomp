#pragma once
#include <cstdint>
#include "runtime.h"

namespace mem {
// A pointer the game hands out that really points into its memory. Some getters return an offset into a process
// that may be gone: dCam_getBody (024F8044) returns the camera process plus 0x248, so while a stage changes and
// there is no camera it returns 0x248, not 0.
inline bool in_mem2(uint32_t a) { return a >= kMem2Start && a < kMem2End; }
}  // namespace mem
