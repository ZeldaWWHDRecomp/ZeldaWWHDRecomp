// Graphics > Depth of field: the game's blur of distant objects (agl::pfx::DepthOfField), and of near ones
// where a scene asks for it. The option is render::depth_of_field (gfx/renderer.h); on is the original game.
//
// Off: while the game draws the effect (027824A8: r3 the effect, r4 the view), the view's parameters
// ask for no near and no far blur, so the game skips those passes itself. They are put back afterwards.
// The vignette (the Telescope's dark ring) is a pass of its own with its own switch and stays.
//
// Two kinds of preset are drawn as they are, blur included:
// - Those that also change colours (Monotone*: the black-and-white scenes) blend colour and blur with one
//   weight in the far pass. Without the blur they would lose their grey.
// - Those with the vignette blur on. The game picks its shader programs when the parameters change
//   (updateShaderPrograms), not at draw time, so with near / far off it would still run the blur passes,
//   with programs chosen for far blur and without the compose pass's depth test.
#include "gfx/renderer.h"
#include "runtime.h"

extern "C" void f_027824A8_orig(Cpu* c);
extern "C" void hook_027824A8(Cpu* c) {
    if (render::depth_of_field()) return f_027824A8_orig(c);
    // the effect: +10 view index mask, +324 / +328 the parameter sets (one per view, or one for all)
    const uint32_t fx = c->r[3], view = c->r[4] & ld32(fx + 0x10);
    uint32_t table = ld32(fx + 0x328);
    if (table && view < ld32(fx + 0x324)) table += 4 * view;
    const uint32_t param = table ? ld32(table) : 0;
    // agl parameters (a bool's value is its first byte): near_enable, far_enable, enable_vignetting_blur,
    // enable_color_control
    constexpr uint32_t kNear = 0x0C, kFar = 0x1C, kVignetteBlur = 0x4C, kColour = 0x6C;
    if (!param || ld8(param + kVignetteBlur) || ld8(param + kColour)) return f_027824A8_orig(c);
    const uint8_t near_on = ld8(param + kNear), far_on = ld8(param + kFar);
    st8(param + kNear, 0);
    st8(param + kFar, 0);
    f_027824A8_orig(c);
    st8(param + kNear, near_on);
    st8(param + kFar, far_on);
}
