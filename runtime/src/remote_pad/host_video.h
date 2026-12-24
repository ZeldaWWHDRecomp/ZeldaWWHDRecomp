// The Linux game's GamePad screen for a phone: the Vulkan renderer hands over pictures, a thread encodes and sends them.
// No protocol.h here: the renderer includes this file (cmake/pipeline_identity_inputs.txt).
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace remote_pad {

struct HostPicture {
    const uint8_t* pixels = nullptr;  // 8-bit RGBA or BGRA as shown (sRGB), rows of width * 4 bytes
    bool bgra = false;
    int width = 0, height = 0;        // host_video_size's
    uint64_t time_ns = 0;             // when its present began (std::chrono::steady_clock)
    std::shared_ptr<const void> owner;  // released (on any thread) once the pixels are no longer read
};

// Render thread, once per present, cheap: a phone wants the picture and it can be encoded
bool host_video_wanted();
// the size to draw the picture at: its own shape, at most 1280 wide, even sides; false: no usable picture
bool host_video_size(float picture_w, float picture_h, int* width, int* height);
// bits a second for that size, or WWHD_REMOTE_VIDEO_KBPS's (null: not set), from 100 to 100000
int64_t host_video_bits(int width, int height, const char* kbps);
// Never waits: with the encoder behind, the newest picture replaces the one waiting. false: not wanted
bool host_video_frame(HostPicture p);
void host_video_stop();  // joins the thread; the next picture starts it again
// the renderer smoke test: pictures go here instead, as if a phone wanted them (render thread; {} ends it)
void host_video_test_sink(std::function<bool(HostPicture)> sink);

struct HostVideo {
    bool supported = false;  // this build sends the picture itself (Linux)
    std::string encoder;     // the encoder in use ("" before the first picture)
    std::string problem;     // why there is no picture ("" for none)
};
HostVideo host_video();

// Start-up: the running game's GamePad boot image (meta/bootDrcTex.tga, an uncompressed 24 or 32-bit TGA) as a
// JPEG for the phone's background (remote_pad.h set_boot_image); nothing without one
void load_boot_image(const std::string& tga);

}  // namespace remote_pad
