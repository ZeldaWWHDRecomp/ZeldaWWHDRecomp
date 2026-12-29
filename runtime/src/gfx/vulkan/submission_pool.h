// The Vulkan renderer's submission ring (backend.cpp): how many submission slots exist at start and
// which slot the next recording uses. Each slot owns a command pool, a fence, a descriptor pool and
// the upload blocks of its submission; a slot is reused only after its fence has signalled, so the
// render thread waits when it comes back round to a slot the GPU has not finished.
//
//   WWHD_VK_SUBMISSION_POOL=N      N slots at start, 4..16 (default 4)
//   WWHD_VK_SUBMISSION_POOL8=1/0   the older name: 1 = 8 slots, 0 = 4; WWHD_VK_SUBMISSION_POOL wins
// The count is the slots in rotation: while "Faster rendering" holds the logic pass's slot out of it (with_held), one
// more is created (at most kMaxSlots), and the default rotates 5 instead of 4 (6 slots in all).
//
// The ring grows past its start size (up to kMaxSlots in all) only while a captured, not yet
// submitted command tail holds the next slot. Pure functions, tested by submission_pool_test.cpp.
#pragma once
#include <cstddef>
#include <cstdlib>
#include <cstring>

namespace gfxvk {
// The running renderer's ring size at start (backend.cpp); 0 before the Vulkan device exists.
unsigned submission_pool_slots();
}

namespace gfxvk::subpool {

constexpr unsigned kMinSlots = 4, kMaxSlots = 16, kDefaultSlots = 4;

struct Choice {
    unsigned slots = kDefaultSlots;
    const char* source = "default";  // the variable that chose it, or "default"
    bool adjusted = false;           // a value was out of range (clamped) or not a number (ignored)
};

// value: WWHD_VK_SUBMISSION_POOL, alias: WWHD_VK_SUBMISSION_POOL8 (either may be null)
inline Choice choose(const char* value, const char* alias) {
    Choice c;
    if (value && *value) {
        char* end = nullptr;
        const long n = std::strtol(value, &end, 10);
        if (end == value || *end) {
            c.adjusted = true;  // not a number: fall back to the alias or the default
        } else {
            c.source = "WWHD_VK_SUBMISSION_POOL";
            c.adjusted = n < long(kMinSlots) || n > long(kMaxSlots);
            c.slots = unsigned(n < long(kMinSlots) ? long(kMinSlots) : n > long(kMaxSlots) ? long(kMaxSlots) : n);
            return c;
        }
    }
    if (alias && *alias) {
        if (!std::strcmp(alias, "1") || !std::strcmp(alias, "0")) {
            c.source = "WWHD_VK_SUBMISSION_POOL8";
            c.slots = *alias == '1' ? 8 : 4;
        } else {
            c.adjusted = true;
        }
    }
    return c;
}

// The slots created at start for a ring of SLOTS rotating ones (choose()) while a slot is held out of the rotation (the
// decomp build's "Faster rendering", cheapib b1 with WWHD_CHEAPIB_B1_SKIP: the logic pass's slot stays held for its
// in-between frames, issue #721): one more for the held slot, and a default size (EXPLICIT false: no variable chose it)
// rotates at least kHeldRotation, since the cheap in-between frames run further ahead of the GPU than full ones (Mac,
// 240 fps: 0.07-0.09 ms of slot waits per frame with 4 rotating, 0.005 with 5). At most kMaxSlots in all.
constexpr unsigned kHeldRotation = 5;
inline unsigned with_held(unsigned slots, bool held, bool explicitSize) {
    if (!held) return slots;
    const unsigned rotating = explicitSize || slots >= kHeldRotation ? slots : kHeldRotation;
    return rotating < kMaxSlots ? rotating + 1 : kMaxSlots;
}

// The ring step after an asynchronous submission: the slot after `active`, or, when that slot still
// holds a captured tail, a new overflow slot while fewer than kMaxSlots exist; otherwise the tail is
// resolved and the slot reused.
enum class Step { Reuse, Grow, ResolveTail };
struct Next {
    size_t index;
    Step step;
};
inline Next next_slot(size_t active, size_t total, bool nextHoldsTail) {
    const size_t next = (active + 1) % total;
    if (!nextHoldsTail) return {next, Step::Reuse};
    if (total < kMaxSlots) return {total, Step::Grow};
    return {next, Step::ResolveTail};
}

}  // namespace gfxvk::subpool
