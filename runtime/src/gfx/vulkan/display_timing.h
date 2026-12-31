// VK_GOOGLE_display_timing for the TV swapchain (Android; every build with cmake WWHD_VK_SMOOTH):
// - observation for the frame breakdown (frame_breakdown.h: fb_display rows) and the counter line
//   "[vulkan display timing]" (WWHD_VK_STATS): on-screen intervals in refreshes;
// - WWHD_VK_DISPLAY_PACING bit 1 requests a time on the refresh grid when the TV frame interval spans multiple
//   refreshes (display_pacing_policy.h). With bit 1 enabled, bit 2 adds one more swapchain image and bit 4
//   lowers the latency target half a refresh after 120 frames without a miss. A miss raises it half a refresh.
//   WWHD_VK_DISPLAY_PACING_Q=0..1 selects the starting quantile of the unpaced latency
//   (default 0.5).
// Without the extension (or off) nothing changes: the present chain is left as it is.
// Off Android the source is checked first (display_timing_source.h; in Steam's Gaming Mode the extension comes from
// gamescope's WSI layer): a trusted refresh duration and past timings that come back, else CPU-side even pacing only.
// Past timings are read count first (gamescope's layer up to 3.16.31 corrupted its memory otherwise, issue #178).
#pragma once
#ifdef WWHD_VK_SMOOTH
#include "loader.h"
#include <cstdint>

namespace gfxvk::display_timing {
bool pacing();   // WWHD_VK_DISPLAY_PACING=1 (Android)
bool wanted();   // pacing or the frame breakdown (Android): ask for the extension
void device_created(VkDevice device, bool extensionEnabled);
// the even-pacing frame interval of the frame being swapped (backend.cpp set_present_interval; 0: none)
void set_interval(uint32_t ns);
#if defined(__ANDROID__) && WWHD_DECOMP
// Game thread: the next true-60 interval in ns, or 0 to keep the console clock.
int64_t single_refresh_interval();
#endif
// the TV swapchain's image count (WWHD_VK_DISPLAY_PACING bit 2: one more, so a frame waiting in the compositor for
// its slot does not take the image the next frame needs)
uint32_t image_count(uint32_t count, uint32_t maxCount);
// the TV present's pNext with a present-time entry (STORAGE lives until vkQueuePresentKHR returns)
struct PresentTimes { VkPresentTimesInfoGOOGLE info{VK_STRUCTURE_TYPE_PRESENT_TIMES_INFO_GOOGLE}; VkPresentTimeGOOGLE time{}; };
const void* chain_present(const void* pNext, PresentTimes& storage, uint64_t frame);
// render thread, once a frame: the finished presentations of the TV swapchain
void poll(VkDevice device, VkSwapchainKHR swapchain);
void report(double frames);
}  // namespace gfxvk::display_timing
#endif
