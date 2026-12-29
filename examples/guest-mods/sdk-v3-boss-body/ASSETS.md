# Boss body lab

`assets/creature.glb` is the coral wanderer of `../sdk-v3-creature` (made by its `assets/make_creature.py`), and
`assets/platform.glb` is the platform of `../world-objects-w0` (made by its `assets/make_fixtures.py`). Both are
original MPL-2.0 models by Lukas S, copied here unchanged so that the package stands alone. `mod.c` is original
MPL-2.0 example code.

The lab runs on Windfall (sea room 11) and places itself from Link's position:
- `lab-platform` is a slab 3.5 m in front of Link with a 6 × 1.5 × 6 m wooden ride box. Walk onto it. After 14 s it
  rises 1.5 m, then slides 4 m to Link's right and back, carrying him. While it does, the creature holds a boss camera
  (`wwhd_actor_camera_frame`, "Boss01" with the lock-on) on Link and itself.
- `lab-creature` appears 1.3 m in front of Link after 3 s, with hit zones on its `head` and `body` bones. Every hit
  logs the zone, weapon, attack type and flags. A boomerang hit on a zone freezes it for 5 s, with a frost tint and
  no animation, and it thaws by itself.

With `../sdk-v3-boss-listener` enabled too, the listener logs the same zone hits from another mod and freezes the
creature through `wwhd_actor_freeze_shared`.

Build each `mod.c` as a PowerPC relocatable `mod.elf` with the guest SDK toolchain (see `../Makefile`) before
packaging. No game models, textures or sounds are included.
