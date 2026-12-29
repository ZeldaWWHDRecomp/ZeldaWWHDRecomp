// cheapib stage 1, the HD shadows' camera on replayed in-betweens (decomp build, fast mode; cheapib.h, #745).
//
// The HD shadow layer (hdLayerShadow_c, drawShadowPass 02736C10) paints in its layer job: pass 0 fits the cascades
// to the camera, fills the shadow environment block (hdShadowEnvironmentParameters_l, 672 B) and renders the shadow
// maps; pass 2 fills the screen-space shadow prepass's uniforms (ShadowPrePass::updateUniforms 0278FF3C, the
// layer's renderer +0x15D4): the camera's view and projection, and the cascade matrices times the view. The prepass
// quad (agl ShaderSetup::primary 027904D0, the "shadow" native packet) turns the depth buffer back into view-space
// positions with them and looks those up in the shadow maps. A replayed in-between runs no layer job, so its depth
// (drawn with this pass's camera) was looked up with the logic pass's view: the shadows moved with the camera within
// a step and jumped back at the next logic pass, at the game's rate.
//
// The shadow maps and the environment block are world-space (the cascades' matrices take world positions): they stay
// the logic pass's (the casters are drawn again with the patched model blocks). Only pass 2 depends on this pass's
// camera: a replayed in-between whose layer view differs from the one the prepass uniforms hold runs drawShadowPass's
// pass 2 again (r4: a render info with mPass 2; it reads the layer's view and projection, which the camera patch of
// cheapib_models.h replay() has set, and the logic pass's cascades), as a full in-between paints it. Pass 2 records
// no display list (uniform writes and the light direction only). The prepass's uniform buffers are double-buffered:
// ShadowPrePass::swapBuffers (0278FEBC, per-frame child 10) points cpuData at the other half on every pass, also on
// replayed ones, and the logic pass's list binds the half its pass 2 wrote. The halves noted after the logic pass's
// paint are set for the call and put back after it, so the replayed calls of the logic list read this pass's values.
// Switch WWHD_CHEAPIB_SHADOW=0 leaves the prepass at the logic pass's camera (debug). Counters with the cheapib
// report ("[cheapib] shadow prepass: ...").
#include "cheapib/cheapib.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "cheapib/shadow_views.h"
#include "guest_addr.h"
#include "ppc.h"
#include "runtime.h"

namespace interp {
uint64_t logic_steps();
}  // namespace interp

namespace cheapib {
namespace {

constexpr uint32_t kDrawShadowPass = 0x02736C10;
constexpr uint32_t kDefaultView = 0x104A2098;  // sLayerShadowDefaultView
// the prepass (agl::shadow_prepass::ShadowPrePass) at the layer's renderer: mFrameCount +0x1CC, mFrames +0x1D0;
// FrameResources (0x1970 bytes) start with 3 agl::UniformBuffer (0x1C bytes: cpuData +4)
constexpr uint32_t kPrePass = 0x15D4, kFrameCount = 0x1CC, kFrames = 0x1D0, kFrameSize = 0x1970;
constexpr uint32_t kBuffers = 3, kBufferSize = 0x1C, kCpuData = 4, kMaxFrames = 2;

// the cpuData of each frame's uniform buffers (the halves pass 2 wrote)
struct Halves {
    uint32_t frames = 0, n = 0;
    uint32_t cpu[kMaxFrames][kBuffers] = {};
};
Halves read_halves(uint32_t layer) {
    Halves h;
    const uint32_t pp = layer + kPrePass, frames = ld32(pp + kFrames), n = ld32(pp + kFrameCount);
    if (frames < 0x10000000 || frames >= 0x50000000 || n == 0) return h;
    h.frames = frames;
    h.n = n < kMaxFrames ? n : kMaxFrames;
    for (uint32_t f = 0; f < h.n; f++)
        for (uint32_t b = 0; b < kBuffers; b++) h.cpu[f][b] = ld32(frames + f * kFrameSize + b * kBufferSize + kCpuData);
    return h;
}
void write_halves(const Halves& h) {
    for (uint32_t f = 0; f < h.n; f++)
        for (uint32_t b = 0; b < kBuffers; b++) st32(h.frames + f * kFrameSize + b * kBufferSize + kCpuData, h.cpu[f][b]);
}

struct G {
    std::mutex mu;  // (the TV's and the GamePad's layers paint on the HD render threads)
    shadow::Views views;
    std::vector<std::pair<uint32_t, Halves>> halves;  // per layer, noted with each paint
    uint64_t reruns = 0, swapped = 0;
    double us = 0;
} g;

bool read_on() {
    const char* e = getenv("WWHD_CHEAPIB_SHADOW");
    const bool on = !e || atoi(e) != 0;
    if (!on) LOG("[cheapib] WWHD_CHEAPIB_SHADOW=0: replayed in-betweens keep the shadow prepass at the logic pass's camera");
    return on;
}

shadow::View view_of(uint32_t layer) {
    using namespace shadow;
    const uint32_t v = layer_view(layer, ld32(layer + kFlags), ld32(layer + kViewPtr), GD(kDefaultView));
    View out;
    memcpy(out.data(), ppc_ptr(v), sizeof out);
    return out;
}

}  // namespace

bool shadow_on() {
    static const bool on = read_on();
    return stage1() && on;
}

// interp_fx hook_02736C10, after drawShadowPass(layer, info) of a painted pass (any thread)
void shadow_note(uint32_t layer, uint32_t pass) {
    if (pass != 2 || !shadow_on()) return;
    const shadow::View v = view_of(layer);
    const Halves h = read_halves(layer);
    std::lock_guard<std::mutex> lk(g.mu);
    g.views.note(layer, interp::logic_steps(), v);
    for (auto& e : g.halves)
        if (e.first == layer) { e.second = h; return; }
    if (g.halves.size() >= shadow::Views::kMaxLayers) g.halves.clear();
    g.halves.emplace_back(layer, h);
}

// cheapib_models.h replay(): a replayed in-between (game thread), after its camera was drawn
void shadow_rerun(Cpu* c) {
    if (!shadow_on()) return;
    const auto t0 = std::chrono::steady_clock::now();
    std::vector<std::pair<uint32_t, Halves>> todo;
    {
        std::lock_guard<std::mutex> lk(g.mu);
        for (const uint32_t layer : g.views.plan(interp::logic_steps(), view_of))
            for (const auto& e : g.halves)
                if (e.first == layer) todo.push_back(e);
    }
    if (todo.empty()) return;
    Cpu cc = *c;
    const uint32_t info = ((cc.r[1] - 0x100) & ~0x3Fu);  // guest scratch below the stack pointer: the render info
    cc.r[1] = info - 0x100;
    uint64_t swapped = 0;
    for (const auto& [layer, logic] : todo) {
        const Halves now = read_halves(layer);
        const bool swap = now.frames == logic.frames && now.n == logic.n && memcmp(now.cpu, logic.cpu, sizeof now.cpu) != 0;
        if (swap) {  // (swapBuffers ran since: the logic pass's halves for the call)
            write_halves(logic);
            swapped++;
        }
        for (uint32_t k = 0; k < 0x20; k += 4) st32(info + k, 0);
        st32(info, 2);  // hdFilterRenderInfo_c::mPass
        guest_call(&cc, kDrawShadowPass, {layer, info});  // (through interp_fx's hook: noted with this view, these halves)
        if (swap) write_halves(now);
    }
    std::lock_guard<std::mutex> lk(g.mu);
    g.reruns += todo.size();
    g.swapped += swapped;
    g.us += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
}

std::string shadow_report() {
    std::lock_guard<std::mutex> lk(g.mu);
    const shadow::Views& v = g.views;
    char b[320];
    snprintf(b, sizeof b, "shadow prepass: %llu replayed passes, %llu layers painted again (%.1f us each; into the logic "
             "pass's swapped halves %llu), %llu with the view unchanged, %llu not painted in the step; %llu paints noted",
             (unsigned long long)v.passes, (unsigned long long)g.reruns, g.reruns ? g.us / g.reruns : 0.0,
             (unsigned long long)g.swapped, (unsigned long long)v.same, (unsigned long long)v.stale,
             (unsigned long long)v.noted);
    g.views.reset_counters();
    g.reruns = g.swapped = 0;
    g.us = 0;
    return b;
}

}  // namespace cheapib
