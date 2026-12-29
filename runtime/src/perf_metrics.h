// Performance overlay measurements. GPU intervals include queue stalls; they are not GPU load.
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace perf {
struct Metric {
    static constexpr unsigned capacity = 120;
    std::array<double, capacity> values{};
    unsigned count = 0, next = 0;
    double current = -1, total = 0;
    void add(double ms) {
        if (!std::isfinite(ms) || ms < 0) return;
        current = ms;
        if (count == capacity) total -= values[next]; else ++count;
        total += values[next] = ms;
        next = (next + 1) % capacity;
    }
    double average() const { return count ? total / count : -1; }
};
// gameStep / gameBetween: the game CPU of passes that ran a game step and of frame interpolation's in-between passes
// (only while frame interpolation runs; their mix is the game metric, whose current value is the last pass's)
struct Snapshot { Metric game, render, gpu, gameStep, gameBetween; };
// Report sampling is active while the Graphics panel (which contains Copy report) is visible.
// overlay_gpu: the overlay wants the GPU interval too (the full overlay; the minimal one shows CPU times only, so no
// GPU timestamps are written for it). The report always gets the GPU interval.
void set_demand(bool overlay, bool report, bool overlay_gpu = true);
bool enabled();
void reset();
uint64_t generation();
// the game thread's pass ended (in_between: frame interpolation's in-between pass, else a game step or no interpolation;
// interpolated: frame interpolation is on, so the two kinds are also measured on their own)
void game_frame(bool in_between = false, bool interpolated = false);
void render_frame();
// Token is the demand generation. Completion callbacks from an old session are discarded.
uint64_t gpu_begin(uint64_t frame);
void gpu_complete(uint64_t frame, uint64_t token, double ns);
void gpu_advance(uint64_t frame);
Snapshot snapshot();
std::string format(const Snapshot&);
std::string summary();
// Debug evidence: count timestamp writes/Metal timing handlers and CPU-clock reads only when on.
void timestamp_read(uint64_t age);
void timestamp_write(); // called only at actual Vulkan timestamp writes
struct Counters { uint64_t gpu_submissions = 0, cpu_reads = 0, timestamp_writes = 0, query_reads = 0, minimum_query_age = UINT64_MAX; };
Counters counters();
} // namespace perf
