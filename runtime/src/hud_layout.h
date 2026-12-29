// The HUD point of a frame: the first layout root (aspect.cpp hook_02877100) drawn into the TV picture.
// Everything drawn there before it is the scene (3D and its post-processing); from it on the HUD, text and
// menus draw. The game side marks each layout root (OP_HUD_LAYOUT) while a renderer feature needs the
// point; the renderer finds the first one on the TV picture with tv_picture():
//   - 60 fps (generated) (framegen.h; Vulkan reproj.cpp): the scene is copied aside there;
//   - FXAA (render::fxaa_before_hud, #587; Vulkan reproj.cpp, Metal display.mm): the scene is smoothed
//     there, so the HUD drawn after it stays sharp;
//   - sharpening and colour saturation (render::post_color_active, #746; gfx/post_color.h): after FXAA, there.
// While none is on nothing is emitted: the command streams are the ones without the features.
#pragma once
#include <cmath>
#include <cstdint>

namespace hud_layout {

// the game side marks the layout roots (any thread after the renderer started)
bool marked();

// a colour target of guest size width x height is the TV picture: 16:9 at the console's size, not the
// GamePad's 854x480 family
inline bool tv_picture(uint32_t width, uint32_t height) {
    return height >= 360 && height != 480 && std::abs((float)width * 9.0f / ((float)height * 16.0f) - 1.0f) <= 0.03f;
}

// Off-TV Play (One screen mode, Android's default; #988): the game first draws the TV's "playing on the Wii U
// GamePad" screen (1920x1080, with layouts: it takes the frame's HUD point), then the game itself into a 16:9
// target of another size (1280x720, the same memory) that it copies to the GamePad's scan. That picture is the
// one shown, so it gets sharpening and colour saturation too: at its own first layout (before its HUD), or, in a
// frame without one there (cutscenes), on the GamePad scan (the whole picture). The GamePad's own 854x480
// screen (TV play) never does.
struct Picture {
    uint32_t addr = 0, width = 0, height = 0;
};
// the GamePad scan's source (the last copy to it) is the game picture
inline bool gamepad_game_picture(uint32_t width, uint32_t height) { return tv_picture(width, height); }
// a layout root on the target at `addr` (guest size) is on the game picture shown on the GamePad
inline bool on_gamepad_picture(const Picture& gamepadSource, uint32_t addr, uint32_t width, uint32_t height) {
    return gamepadSource.addr == addr && gamepadSource.width == width && gamepadSource.height == height &&
           gamepad_game_picture(width, height);
}

}  // namespace hud_layout
