// SPDX-License-Identifier: MPL-2.0
// tingle_bottle.h (#859): when the Tingle Bottle's use is refused, and how often its notice shows.
#include "mods/tingle_bottle.h"

#include <cassert>
#include <iostream>

namespace tb = mods::tingle_bottle;

int main() {
    // the bottle on any of the buttons, no event running: refused (Miiverse never answers in the port)
    for (uint32_t button = 0; button < tb::kButtons; ++button) assert(tb::refuse(button, tb::kItem, false));
    assert(!tb::miiverse_available());
    // an event already running: the game's own check does nothing, left to it
    assert(!tb::refuse(0, tb::kItem, true));
    // other items, and a button number out of range: the game as it is
    assert(!tb::refuse(0, 0x50, false) && !tb::refuse(1, 0x20, false) && !tb::refuse(2, 0xFF, false));
    assert(!tb::refuse(tb::kButtons, tb::kItem, false));
    // one notice per use: the first press shows it, a held button or a quick second press doesn't, later it does
    assert(tb::notice_due(1000, 0, false));
    assert(!tb::notice_due(1016, 1000, true) && !tb::notice_due(3999, 1000, true));
    assert(tb::notice_due(4000, 1000, true));
    std::cout << "Tingle Bottle checks passed\n";
    return 0;
}
