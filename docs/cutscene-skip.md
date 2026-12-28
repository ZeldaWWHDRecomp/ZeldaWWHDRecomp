# Skipping cutscenes

Hold **+** for 0.8 seconds during a cutscene and the rest of it runs through silently until Link is under control
again. The picture fades to black; a skip longer than 2 seconds then shows the scene racing by, with a small line that
says how much of the scene has run. A short press only shows the hint. The option is *Skip cutscenes*
(`mod.cutscene-skip.enabled`, `WWHD_MOD_CUTSCENE_SKIP`), off by default.

## How it works

The game has no skip of its own for its cutscenes, and an event's effects are spread over the actors that take part.
So nothing is jumped over: every logic step of the event runs, and flags, items, positions, the next event and
the music are the event's own.

| File | Owns |
|---|---|
| `runtime/src/mods/cutscene_skip.h` | the rules: the hold, the pages, what ends a skip (pure, `cutscene_skip_test`) |
| `runtime/src/mods/cutscene_skip.cpp` | reading the event, how many steps run per shown frame, the clock rate |
| `runtime/src/interp.cpp` `hook_0203593C` | the extra steps before the shown one |
| `runtime/src/mods/fast_forward.cpp` | the clock: `fast_forward_skip`; silence is in `audio_out.cpp` |
| `runtime/src/overlay/cutscene_cover.cpp` | the hint, the fade, the *Skipping* line, the notice |
| `runtime/src/mods/cutscene_race.h` | when the picture is black and how frames blend (pure, `cutscene_skip_test`) |
| `runtime/src/gfx/vulkan/present.cpp` `show_running_picture` | the blend of the painted frames |

- An extra step is a whole frame of the game that is never painted. What painting would end, the step ends itself: the
  models' jobs on the `update_ubo` thread (027F9AC0, 027F9A10, 027F9A7C) and the draw lists (025F03C4). Without that a
  job or a list outlives the model it belongs to.
- An extra step keeps the game's draw methods, a third of its cost, because they are part of the logic: the play scene's
  draw moves the collision and changes the stage (025AF8A0), and an actor's draw decides whether it runs on the next
  step (`fopAc_Draw` 025D4654, `fopAcCnd_NODRAW_e`).
- What only prepares the picture is left out of an extra step: the models' view matrices (027F55FC) and the layouts'
  pane matrices (028766CC).
- While a skip runs, the wait for the `update_ubo` job (027F9994) reads the job's flag without the queue's lock. The game's loop takes the
  lock again at once, which on host threads keeps the job from setting the flag.
- The message box and its page icon are hidden while the scene races by (`hud_fade.cpp`): blended frames would lay one
  page's text over the next.
- Extra steps run for 60 ms before each painted one, so about 15 frames a second are seen. Each is blended over the ones
  before it, so a hard cut melts instead of flashing.
- Before each extra step the game's loader threads are waited for (at most 200 ms).
- The clock's rate follows the steps run per host time, up to 32 times.
- While a stage loads (no Link yet) no extra steps run: they would only wait for the loader and audio threads.
- The icon of a waiting page, and a question, are read from what the game draws. So a page is painted until its icon is
  seen, and once more on the step before A.
- A page gets A for one frame once its icon has been up for 15 steps: the game takes no A sooner. Text appears at once
  (`instant_text.cpp`), as with the Instant text option.

## What ends it

- Link under control for 4 steps: done, without a notice.
- A question, a number entry, a shop, a menu, the Picto Box or the wind compass: the player's turn, with a notice.
- No progress of the event for 1800 steps (300 while Link conducts): a notice says that part cannot be skipped.
- A loaded state or a lost focus ends it without a notice.
