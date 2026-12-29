#pragma once
// The renderer's side of leiasr.h: the shared textures as images, and the order of the two APIs' work.
// One frame: the pair is composed and submitted; Direct3D waits for it, weaves and signals; the rest of the frame
// (the woven picture into the window) is submitted behind a wait for that signal. The CPU waits for none of it.
#ifdef _WIN32
#include "backend.h"
namespace gfxvk {
void leiasr_device_supported(bool on);  // device creation: the sharing extensions and timeline semaphores are enabled
// The image to compose the pair into (2 x width, left eye first), null when this frame cannot be woven. Compose it
// to VK_IMAGE_LAYOUT_GENERAL, then call leiasr_weave(): the woven picture (window size), or null after a failure.
Surface* leiasr_begin(Screen& tv);
Surface* leiasr_weave();
void leiasr_frame();  // every frame, before the TV window presents: ends the session when the mode is left
// backend.cpp: everything recorded so far is on the queue when this returns, and the calling thread may use the queue
void submit_before_external_work();
}
#endif
