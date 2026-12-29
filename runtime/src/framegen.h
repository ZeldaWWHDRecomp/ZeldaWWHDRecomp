// 60 fps (generated), the game side: the switch, and what the game thread hands the renderer. The
// game stays at its own 30 fps; after each real frame the Vulkan renderer makes an in-between one on
// the GPU by reprojecting the real picture with the scene's depth to the camera moved on by half its
// last step, and shows it half a frame later (gfx/vulkan/reproj.cpp). The HUD stays where it is.
// From Nycolazs/WindWakerHD-Android-Plus (vk/reproj.cpp 84b0ff2) via GreenNaugahyde/ZeldaWWHDRecompAndroid
// v0.9.9 (db65d60), MPL-2.0; the capture and present steps are this port's own.
//
// The Settings window's Graphics > Frame rate "60 fps (generated)" (saved as fpsGenerated) or
// WWHD_FRAMEGEN=1/0 (wins, not saved) chooses it; it runs on Vulkan only, and only while frame
// interpolation is off (choosing it in the menus also clears this choice). While
// it does not run nothing below emits a command: the GX2 command streams are the ones without the feature.
#pragma once
#include <cstdint>

namespace framegen {

// it runs now: chosen, the Vulkan renderer, and no other 60 fps mode (any thread after the renderer started)
bool requested();
// the player's choice (or WWHD_FRAMEGEN); set_chosen is ignored while WWHD_FRAMEGEN is set
bool chosen();
void set_chosen(bool on);
bool env_override();
// it can run here: the Vulkan renderer
bool available();

// OP_FRAMEGEN_CAMERA payload (words): eye xyz, center xyz, up xyz, fovy (degrees, as the camera holds
// it), near, far, tan(fovy/2) of the projection the scene is drawn with (the aspect's Vert+ and the
// gameplay FOV scale applied: aspect.cpp scene_tan_half_fovy), the temporal anti-aliasing's jitter of this pass
// (x, y: the picture's content moved by x of its width and y of its height; 0 while off, gfx/taa.h), flags
constexpr uint32_t kCameraWords = 16;
enum CameraFlags : uint32_t {
    kInterp = 1,       // frame interpolation (interp_on): it already draws in-between frames
    kFastForward = 4,  // (2 was True 60, retired) fast forward: frames come faster than the game's 30
};

// game thread, after camera_draw (interp.cpp hook_024FFC40): the camera this frame's scene is drawn
// with, in order with the frame's commands. `flags`: CameraFlags of the frame. Called while 60 fps (generated) or
// temporal anti-aliasing runs (both read it).
void camera_drawn(uint32_t camera, uint32_t flags);

}  // namespace framegen
