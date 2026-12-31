// "Play on this computer" (Settings > Online): a second copy of this game on the same computer, each with its own
// controller and folder, connected over loopback (docs/online-coop.md). Desktop only.
#pragma once

namespace mods::coop::local {

// draws its part of Settings > Online (main thread)
void draw();
// each game frame, from the session's poll: player 2's copy places its window and follows player 1's life
void tick();

}  // namespace mods::coop::local
