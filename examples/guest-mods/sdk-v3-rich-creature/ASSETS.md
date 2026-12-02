# Original moor wyrm

`assets/wyrm.glb` (the creature) and `assets/hall.glb` (the plain hall it lives in) are made by `assets/make_wyrm.py` for
this example, MPL-2.0. The meshes, the rig, the painted pictures and the twelve clips are original; the script uses only
Python's standard library. No game models, textures, shaders or animations are included.

The wyrm is 12 m long: a chain of 22 spine bones from the neck (the root, at the model's origin) to the tail, and a head
with a jaw and two eyelids. Every bone has an identity bind rotation (+Z ahead, +Y up). Units are metres. Its materials are
`hide`, `crest` (cut-out, double-sided), `eye` and `gem`.

| Clips | Use |
| --- | --- |
| `rest`, `doze`, `look`, `crawl`, `hold` | calm states |
| `rear`, `roar`, `strike`, `stuck`, `coil`, `shake`, `hurt` | played once, by code |

`mod.c` takes it through a round of states. Each plays one clip with its own blend time and speed and does something at
one moment of it; `coil` is also played backwards, when the wyrm wakes up. Hitting its head or neck plays `hurt`.

To see it, build the package with the Mod Manager, open the world editor and warp to the stage
`stage:sdk-v3-rich-creature/hall`. The example requires Story Notebook.
