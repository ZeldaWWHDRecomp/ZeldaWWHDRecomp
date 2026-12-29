#pragma once
#include <SDL3/SDL.h>
namespace mods {
bool handle_mouse_event(const SDL_Event& event);
void update_mouse();
// Issue #733 (menu_pointer.h): the host's game loop, each frame: a game menu the mouse can use is open (any thread)
void set_mouse_menu(bool open);
// the policy's one-shot "hide the pointer until the mouse moves" (the host's idle hide does it: gfx/vulkan/backend.cpp)
bool take_mouse_menu_hide();
}
