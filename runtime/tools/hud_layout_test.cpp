// SPDX-License-Identifier: MPL-2.0
// hud_layout.h: which colour target is the TV picture, and the game picture on the GamePad in Off-TV Play (#988)
#include "hud_layout.h"
#include <cassert>
#include <cstdio>

int main() {
    using namespace hud_layout;
    // the TV picture: 16:9 at the console's sizes, not the GamePad's own 854x480 screen
    assert(tv_picture(1920, 1080) && tv_picture(1280, 720));
    assert(!tv_picture(854, 480) && !tv_picture(640, 480) && !tv_picture(320, 180));
    // Off-TV Play: the game draws itself at 1280x720 into the TV buffer's memory (F5807800) and copies that to the
    // GamePad scan; the TV's "playing on the GamePad" screen is 1920x1080 at the same address
    const Picture offTv{0xF5807800, 1280, 720};
    assert(gamepad_game_picture(offTv.width, offTv.height));
    assert(on_gamepad_picture(offTv, 0xF5807800, 1280, 720));
    assert(!on_gamepad_picture(offTv, 0xF5807800, 1920, 1080));  // the TV screen: the frame's own HUD point
    assert(!on_gamepad_picture(offTv, 0xF4000000, 1280, 720));   // another target of that size
    // TV play: the GamePad's own 854x480 screen never gets the TV's sharpening and colour saturation
    const Picture tvPlay{0xF6000000, 854, 480};
    assert(!gamepad_game_picture(tvPlay.width, tvPlay.height));
    assert(!on_gamepad_picture(tvPlay, 0xF6000000, 854, 480));
    // nothing copied to the GamePad yet
    assert(!on_gamepad_picture(Picture{}, 0, 0, 0));
    std::puts("hud_layout: ok");
    return 0;
}
