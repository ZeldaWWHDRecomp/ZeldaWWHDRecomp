#pragma once
// Quit (issue #849): Quit Game shuts the renderer's caches down (gx2::shutdown_vulkan_caches) while the game
// still runs and sends frames; on Android the process ends only when the activity has closed, seconds later. From
// the shutdown on, the GX2 render thread runs no command but fences (the game's waits for the GPU end, so no game
// thread hangs) and no longer presents. The gate closes under the execution lock, so no command is half run.
#include <atomic>

namespace gx2::render_gate {
inline std::atomic<bool>& closed_flag() {
    static std::atomic<bool> closed{false};
    return closed;
}
inline void close() { closed_flag().store(true, std::memory_order_release); }
inline bool closed() { return closed_flag().load(std::memory_order_acquire); }
// whether a command runs: all while open; only fences once closed
inline bool runs(bool fence) { return fence || !closed(); }
}  // namespace gx2::render_gate
