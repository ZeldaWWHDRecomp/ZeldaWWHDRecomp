#include "perf_metrics.h"
#include "render_prof.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>

namespace perf {
namespace {
std::atomic<bool> active{false};
std::atomic<bool> gpuWanted{false};  // GPU timestamps for this demand (set_demand)
std::atomic<uint64_t> epoch{1};
std::atomic<uint64_t> gpuCount{0}, cpuCount{0}, timestampCount{0}, queryReads{0}, minimumQueryAge{UINT64_MAX};
std::mutex mutex;
Snapshot data;
// Bounded storage; a very late result is dropped rather than blocking or growing memory.
struct GpuFrame {
    uint64_t frame = UINT64_MAX, token = 0;
    unsigned pending = 0, submissions = 0;
    bool invalid = false;
    double ns = 0;
};
std::array<GpuFrame, 64> gpu;
uint64_t advanced = 0;
void publish() {
    for (auto& f : gpu) if (f.frame != UINT64_MAX && f.frame < advanced && !f.pending) {
        if (!f.invalid && f.submissions) data.gpu.add(f.ns / 1e6);
        f = {};
    }
}
void sample(bool game, int kind = 0) {  // kind: 1 a game-step pass, 2 an in-between pass (interpolated game passes)
    struct Baseline { uint64_t token = 0, cpu = 0; };
    thread_local Baseline baseline;
    if (!enabled()) { baseline = {}; return; }
    const uint64_t token = generation();
    const uint64_t cpu = rprof::thread_cpu_ns();
    ++cpuCount;
    std::lock_guard<std::mutex> lock(mutex);
    if (!active || token != epoch) { baseline = {}; return; }
    if (baseline.token == token && baseline.cpu && cpu >= baseline.cpu) {
        const double ms = double(cpu - baseline.cpu) / 1e6;
        (game ? data.game : data.render).add(ms);
        if (kind) (kind == 2 ? data.gameBetween : data.gameStep).add(ms);
    }
    baseline = {token, cpu};
}
std::string time(const Metric& m) {
    if (!m.count) return "n/a";
    char b[100];
    snprintf(b, sizeof b, "%.2f ms (avg %.2f)", m.current, m.average());
    return b;
}
}
void set_demand(bool overlay, bool report, bool overlay_gpu) {
    // WWHD_PERF_METRICS_DEBUG (render_prof.cpp logs the summary every 120 frames): measured without the overlay too
    static const bool forced = getenv("WWHD_PERF_METRICS_DEBUG") != nullptr;
    const bool wanted = overlay || report || forced;
    gpuWanted.store(report || (overlay && overlay_gpu), std::memory_order_relaxed);
    if (active.load(std::memory_order_relaxed) == wanted) return;
    std::lock_guard<std::mutex> lock(mutex);
    active = false;
    ++epoch;
    data = {};
    gpu = {};
    advanced = 0;
    active.store(wanted, std::memory_order_release);
}
bool enabled() { return active.load(std::memory_order_acquire); }
void reset() {
    std::lock_guard<std::mutex> lock(mutex);
    ++epoch; data = {}; gpu = {}; advanced = 0;
}
uint64_t generation() { return epoch.load(std::memory_order_acquire); }
void game_frame(bool in_between, bool interpolated) { sample(true, interpolated ? (in_between ? 2 : 1) : 0); }
void render_frame() { sample(false); }
uint64_t gpu_begin(uint64_t frame) {
    if (!enabled() || !gpuWanted.load(std::memory_order_relaxed)) return 0;
    std::lock_guard<std::mutex> lock(mutex);
    if (!active) return 0;
    auto& f = gpu[frame % gpu.size()];
    if (f.frame != frame) { f = {}; f.frame = frame; f.token = epoch; }
    ++f.pending; ++f.submissions; ++gpuCount;
    return f.token;
}
void gpu_complete(uint64_t frame, uint64_t token, double ns) {
    if (!token || !enabled()) return;
    std::lock_guard<std::mutex> lock(mutex);
    auto& f = gpu[frame % gpu.size()];
    if (!active || token != epoch || f.token != token || f.frame != frame || !f.pending) return;
    --f.pending;
    if (!std::isfinite(ns) || ns <= 0) f.invalid = true; else f.ns += ns;
    publish();
}
void gpu_advance(uint64_t frame) {
    if (!enabled()) return;
    std::lock_guard<std::mutex> lock(mutex);
    advanced = frame;
    publish();
}
Snapshot snapshot() { std::lock_guard<std::mutex> lock(mutex); return data; }
std::string format(const Snapshot& s) {
    std::string out = "Game CPU: " + time(s.game);
    // with frame interpolation: the passes that run a game step and the in-between passes on their own (the game metric's
    // current value is whichever pass ran last, its average their mix)
    if (s.gameStep.count && s.gameBetween.count) {
        double worst = 0;
        for (unsigned i = 0; i < s.gameStep.count; ++i) worst = std::max(worst, s.gameStep.values[i]);
        char b[160];
        snprintf(b, sizeof b, "; game steps %.2f ms (worst %.2f), in-between frames %.2f ms", s.gameStep.average(), worst,
                 s.gameBetween.average());
        out += b;
    }
    return out + "\nRender CPU: " + time(s.render) + "\nGPU interval: " + time(s.gpu) + "\n";
}
std::string summary() { return format(snapshot()); }
void timestamp_read(uint64_t age) {
    ++queryReads;
    auto minimum = minimumQueryAge.load();
    while (age < minimum && !minimumQueryAge.compare_exchange_weak(minimum, age)) {}
}
void timestamp_write() { ++timestampCount; }
Counters counters() { return {gpuCount.load(), cpuCount.load(), timestampCount.load(), queryReads.load(), minimumQueryAge.load()}; }
}
