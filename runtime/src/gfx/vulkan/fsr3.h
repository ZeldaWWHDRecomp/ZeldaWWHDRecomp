// AMD FidelityFX Super Resolution 3 (the FSR 3.1 upscaler of SDK v1.1.4, runtime/third_party/fsr3) as the
// Vulkan renderer's temporal anti-aliasing (#1033: the Anti-aliasing setting's "Temporal (experimental)",
// gfx/taa.h): its seven compute passes at the picture's own size (render size = output size), without
// sharpening, compiled at run time with the port's glslang. The host side is this port's own, after the SDK's
// ffx_fsr3upscaler.cpp: its resources, constants, clears and dispatch order.
#pragma once
#include <cstdint>

namespace gfxvk {
struct Surface;
namespace fsr3 {
struct Frame {
    Surface* color = nullptr;   // the jittered picture (sampled; A2B10G10R10, RGBA8 or RGBA16F)
    Surface* depth = nullptr;   // its depth, 0 near .. 1 far, as R32F (sampled)
    Surface* motion = nullptr;  // previous - current position of each pixel, in pixels (RG of a float image; sampled)
    Surface* target = nullptr;  // receives the result (a copy; its size and format as color's)
    float jitterX = 0, jitterY = 0;  // the content's move by the jitter, in pixels (right, down)
    float tanHalfY = 0, znear = 1, zfar = 100000;
    float frameMs = 16.7f;
    bool reset = false;
};
// records the passes into the current command buffer (outside any render pass); false: not run (logged)
bool run(const Frame& f);
// the device can run it (checked once the renderer is up)
bool supported();
}  // namespace fsr3
}  // namespace gfxvk
