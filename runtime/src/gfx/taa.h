// Temporal anti-aliasing (experimental, #1033: the Anti-aliasing setting's Temporal choice, render::taa()).
//
// Game thread: every presented frame's scene is drawn with its projection moved by a sub-pixel (Halton 2,3, eight
// phases), through the camera's HD projection offset (dCamera_c's sead projection, aspect::g_hd_projection: its
// mOffsetX / mOffsetY move the picture by that fraction of its width / height; the game sets them itself only for a
// zoomed view, and its value stays the base the jitter is added to). camera_drawn after each camera_draw (the pass's
// camera: with frame interpolation or true N every presented frame gets its own jitter). jitter() gives this pass's
// jitter to the renderer with the camera (framegen.h OP_FRAMEGEN_CAMERA payload).
//
// Render thread: note_camera keeps the frame's camera and the one before; at the HUD point the renderer reprojects the
// scene's depth with them into camera-only motion vectors (the objects' own movement is not known: moving things
// leave trails, as documented) and runs its temporal scaler at the picture's own size (Metal: MetalFX, display.mm;
// Vulkan: AMD FSR 3, vulkan/fsr3.h), the HUD drawn after it. A camera cut (as the interpolation's: an eye step of 400
// or a turn of 0.5 rad and more), a new picture size or a frame without camera resets the history.
//
// With 60 fps and more: the temporal scaler runs on every presented frame the game draws. Frame interpolation and true N
// draw each presented frame with its own camera, so each gets its own jitter and is accumulated in turn (the history
// steps at the presented rate). 60 fps (generated) makes its in-between frames from the anti-aliased real one (the
// scene copy follows the scaler), so they are smoothed too but add nothing to the history and carry no jitter.
//
// The jitter's direction as each scaler wants it: FSR 3 the content's move (+jitter(), in pixels: measured on raw
// frames), MetalFX the reverse (WWHD_TAA_JITTER_SIGN overrides either, for tests).
#pragma once
#include <cstdint>

namespace taa {
// game thread
void camera_drawn(uint32_t camera);  // after camera_draw (interp.cpp hook_024FFC40)
void jitter(float& x, float& y);     // this pass's jitter: the content moved by x of the width, y of the height (0 off)

// render thread
struct Camera {
    float eye[3], center[3], up[3];
    float tanY = 0, znear = 1, zfar = 100000, jx = 0, jy = 0;  // jx/jy as jitter()
    uint64_t frame = ~0ull;
    bool valid = false;
};
void note_camera(const uint32_t* words, uint32_t n, uint64_t frame);  // OP_FRAMEGEN_CAMERA
const Camera& current();
const Camera& previous();
// the history is to be dropped this frame: no camera yet, or a cut between the previous camera and this one
bool reset(uint64_t frame);
// the camera's view-projection without its jitter, for a picture of aspect `aspect` (column major; clip z -1..1 as
// the game's: a depth buffer value d is z = 2 d - 1), and its inverse
void view_projection(const Camera& c, float aspect, float vp[16]);
bool invert(const float m[16], float out[16]);
}  // namespace taa
