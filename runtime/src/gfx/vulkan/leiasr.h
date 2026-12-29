// LeiaSR (Simulated Reality) output for glasses-free 3D monitors: Acer SpatialLabs, Samsung Odyssey 3D and
// others with Leia's runtime. The runtime weaves a side-by-side pair into the lens pattern of the panel for
// the tracked position of the viewer's eyes. It comes with the monitor's software and is loaded only when
// the 3D output is chosen; nothing of it is shipped with the game or needed to run it. Windows only.
//
// The runtime's weavers draw with Direct3D or OpenGL, so the pair and the woven picture are textures shared
// between the renderer and a Direct3D 11 device on the same GPU, ordered by one shared fence. No Vulkan here:
// leiasr_present.cpp imports the handles.
#pragma once
#include <atomic>
#include <cstdint>

namespace leiasr {

enum class Status : int {
    Idle,          // not used yet
    NoRuntime,     // the runtime is not installed, or too old
    NoService,     // installed, but its service does not answer
    Failed,        // no weaver or no shared textures (the log says which)
    OffDisplay,    // ready, but the window is not (wholly) on the 3D display
    Weaving,
};
inline std::atomic<Status> currentStatus{Status::Idle};  // written by the render thread
inline Status status() { return currentStatus.load(std::memory_order_relaxed); }
inline const char* status_text() {  // for the settings window
    switch (status()) {
        case Status::NoRuntime: return "LeiaSR runtime not found. Install the software of your 3D monitor.";
        case Status::NoService: return "The LeiaSR service does not answer. Is the 3D monitor connected?";
        case Status::Failed: return "LeiaSR could not start on this system (the log says why).";
        case Status::OffDisplay: return "2D: the game window must be fully visible on the 3D monitor.";
        case Status::Weaving: return "3D is active.";
        default: return "";
    }
}

#ifdef _WIN32
// Render thread. Handles are NT handles owned by the session.
struct Shared {
    void* input = nullptr;     // the pair, 2 * width x height, R8G8B8A8_UNORM, display-encoded; left eye first
    void* output = nullptr;    // the woven picture, width x height, same format
    void* fence = nullptr;     // D3D11 fence (timeline)
    uint32_t width = 0, height = 0;
};
// The session for this window, GPU and size, made again when one of them changes; null: not available
// (status() tells why; tried again every few seconds).
const Shared* session(void* hwnd, const uint8_t luid[8], uint32_t width, uint32_t height);
// session() would release the current textures: the renderer drops its imports first
bool session_changes(void* hwnd, uint32_t width, uint32_t height);
bool on_display();             // the window can be woven where it is now
bool weave(uint64_t waitValue, uint64_t signalValue);  // queued on the GPU; false: the session is closed
void lens(bool on);            // displays that can switch to 2D: ask for 3D only while the picture is woven
void close();
#endif

}  // namespace leiasr
