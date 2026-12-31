#include "gfx/depth_peek.h"
#include "gfx/capture_schedule.h"
#include "../fixed_seed.h"
#include "gfx/tall_gamepad.h"
#include "platform/present_observer.h"
#include "platform/r5_slow_render.h"
#include "gfx/display_modes.h"
#include "../game_clock.h"
#include "../no_destroy.h"
#include "vsync_pacing.h"
#include "../mods/fast_forward.h"
#if defined(__ANDROID__) && WWHD_ONLINE
#include "../mods/coop_net.h"
#endif
#include "../mods/mod_actor_shadow_proof.h"
#include "../platform/host.h"
#ifdef __APPLE__
#include <pthread/qos.h>
#endif
#include <condition_variable>
#include <deque>
// GX2 core: command execution, display lists, context states, draws, clears,
// copies and presentation.
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <atomic>
#include "render_gate.h"
#include <mutex>
#include <thread>
#include <unordered_map>
#include <string>
#include <vector>
#include <vector>

#include "gx2.h"
#include "gx2_cmd.h"
#include "submitted_uniforms.h"
#include "../cloud_proto.h"
#include "gx2_regs.h"
#include "register_blocks.h"
#include "gx2_texture_regs.h"
#include "backend_hooks.h"
#include "state_groups.h"
#include "register_class.h"
#include "thread_identity.h"
#ifdef WWHD_HAS_VULKAN
#include "gfx/vulkan/api.h"
#include "gfx/vulkan/background_checkpoint.h"
#endif
#include "runtime.h"
#include "hot_wait.h"
#include "savestate.h"
#include "draw_run_census.h"
#include "gfx/draw_batch.h"
namespace draw_batch {  // (gfx/draw_batch.h: defined here, once; draw_runs.h)
thread_local const Batch* t_current = nullptr;
thread_local bool t_consumed = false;
CanHold g_canHold = nullptr;
}  // namespace draw_batch
#include "state_metadata_validation.h"
#include "guest_addr.h"
#include "../aspect.h"
#include "gfx/stereo.h"
#include "gfx/renderer.h"
#include "platform/perf_hint.h"
#include "platform/thread_sampler.h"
#include "render_prof.h"
#ifdef WWHD_NATIVE_DRAW
#include "native_draw.h"
#include "native_pass.h"
#include "native_j3d_desc.h"
#include "native_j3d_desc_draw.h"
#include "native_draw/j3d_desc_depth_inst.h"
#endif
#ifdef WWHD_VK_SMOOTH
#include "../gfx/vulkan/frame_breakdown.h"
#include "../gfx/vulkan/smooth_defaults.h"
#if defined(__ANDROID__) && WWHD_DECOMP
#include "../gfx/vulkan/display_timing.h"
#include "../t60/t60.h"
#endif
#endif
#include "native_coverage.h"
#include "register_forward.h"
#include "../latency_test.h"
#ifdef WWHD_DECOMP_FAST
#include "../cheapib/cheapib.h"  // cheap in-between frames (WWHD_CHEAPIB)
#include "../cheapib/ib_census.h"  // its draw census / checker (WWHD_IB_CENSUS)
#include "../drawoff/drawoff.h"  // the DrawDone wait off the critical path (WWHD_DRAWOFF)
#endif
#include "due_ticks.h"  // the held-frame due check without a clock call (WWHD_PRESENT_DUE_TICKS)

#ifdef WWHD_DECOMP_FAST
static void note_frames_done();  // (drawoff c2 flip times, update_flips)
#endif
using namespace Latte;

namespace gx2 {

#ifdef __ANDROID__
static std::atomic<bool> g_backgrounded{false}, g_paused{false};
void set_app_backgrounded(bool backgrounded) {
    g_backgrounded.store(backgrounded);
    if (!backgrounded) g_backgrounded.notify_all();
}
#endif

// ---------------------------------------------------------------- register file and context states
static uint32 g_regs[kNumRegs];
static uint32* g_shadow = nullptr;  // register copy of the active GX2ContextState
static bool g_shadow_lazy = false;  // true after set_context(): g_regs is authoritative until next switch/save
static uint32 g_shadow_prim = 0;    // last VGT_PRIMITIVE_TYPE written via registers (draw() mutates g_regs directly)
static std::unordered_map<uint32, std::vector<uint32>> g_contexts;
static std::recursive_mutex g_exec_mutex;
static RegisterBlocks<kNumRegs> g_register_blocks;

uint32* regs() { return g_regs; }

// Register writes that can change how shaders are translated bump g_shader_state_gen; the
// renderer reuses its last shader lookup while it is unchanged. Uniforms, uniform/vertex buffer
// addresses and rewrites of an identical value don't count.
extern "C" {
uint64_t g_shader_state_gen = 1;
uint64_t g_vk_vs_shader_gen = 1;
uint64_t g_vk_ps_shader_gen = 1;
}

static void sync_shadow() {
    if (!g_shadow || !g_shadow_lazy) return;
    const uint32 savedPrim = g_regs[uint32(REGADDR::VGT_PRIMITIVE_TYPE)];
    g_regs[uint32(REGADDR::VGT_PRIMITIVE_TYPE)] = g_shadow_prim;
    g_register_blocks.save(g_shadow, g_regs);
    g_regs[uint32(REGADDR::VGT_PRIMITIVE_TYPE)] = savedPrim;
}

static inline void bump_all_vk_stage_gens() {
    ++g_vk_vs_shader_gen;
    ++g_vk_ps_shader_gen;
}

enum : uint8_t {
    kStVsShader = 1u << 0,
    kStPsShader = 1u << 1,
};
static uint8_t g_vk_stage_tag[kNumRegs];
static uint32_t g_vk_stage_mask[kNumRegs];

static void build_vk_stage_tables() {
    memset(g_vk_stage_tag, 0, sizeof(g_vk_stage_tag));
    memset(g_vk_stage_mask, 0, sizeof(g_vk_stage_mask));
    auto mark = [](uint32 r, uint8_t tag, uint32 mask) {
        g_vk_stage_tag[r] |= tag;
        g_vk_stage_mask[r] |= mask;
    };
    mark(uint32(REGADDR::VGT_GS_MODE), kStVsShader | kStPsShader, 3u);
    mark(uint32(REGADDR::VGT_PRIMITIVE_TYPE), kStPsShader, 0x3Fu);
    mark(uint32(REGADDR::SQ_CONFIG), kStVsShader | kStPsShader, ~0u);
    for (uint32 i = 0; i < 32; ++i) mark(mmSQ_VTX_SEMANTIC_0 + i, kStVsShader | kStPsShader, ~0u);
    mark(uint32(REGADDR::PA_CL_VTE_CNTL), kStVsShader | kStPsShader, ~0u);
    mark(mmVGT_STRMOUT_EN, kStVsShader | kStPsShader, ~0u);
    for (uint32 i = 0; i < 4; ++i) mark(mmVGT_STRMOUT_VTX_STRIDE_0 + i * 4, kStVsShader | kStPsShader, ~0u);
    mark(uint32(REGADDR::PA_CL_CLIP_CNTL), kStVsShader | kStPsShader, (1u << 19) | (1u << 26) | (1u << 27));
    mark(uint32(REGADDR::DB_DEPTH_CONTROL), kStVsShader | kStPsShader, 0x83u);
    mark(mmSPI_VS_OUT_CONFIG, kStVsShader | kStPsShader, ~0u);
    mark(mmPA_CL_VS_OUT_CNTL, kStVsShader | kStPsShader, ~0u);
    for (uint32 u = 0; u < LATTE_NUM_MAX_TEX_UNITS; ++u) {
        const uint32 vsBase = uint32(REGADDR::SQ_TEX_RESOURCE_WORD0_N_VS) + u * 7;
        mark(vsBase + 0, kStVsShader, 7u);
        mark(vsBase + 1, kStVsShader, 0x3F00000u);
        mark(vsBase + 4, kStVsShader, 0x300u);
        const uint32 psBase = uint32(REGADDR::SQ_TEX_RESOURCE_WORD0_N_PS) + u * 7;
        mark(psBase + 0, kStPsShader, 7u);
        mark(psBase + 1, kStPsShader, 0x3F00000u);
        mark(psBase + 4, kStPsShader, 0x300u);
    }
    for (uint32 t = 0; t < LATTE_NUM_MAX_TEX_UNITS * 3; ++t) {
        const uint32 smp = uint32(REGADDR::SQ_TEX_SAMPLER_WORD0_0) + t * 3;
        mark(smp, t >= LATTE_NUM_MAX_TEX_UNITS ? kStVsShader : kStPsShader, 0xF8000000u);
    }
    for (uint32 i = 0; i < 10; ++i) mark(mmSPI_VS_OUT_ID_0 + i, kStVsShader | kStPsShader, ~0u);
    mark(mmSPI_PS_IN_CONTROL_0, kStVsShader | kStPsShader, 0x03FFFD3Fu);
    for (uint32 i = 0; i < 32; ++i) mark(mmSPI_PS_INPUT_CNTL_0 + i, kStVsShader | kStPsShader, ~0u);
    mark(mmSPI_PS_IN_CONTROL_1, kStPsShader, 0x1FF00u);
    mark(mmCB_SHADER_MASK, kStPsShader, ~0u);
    mark(mmCB_SHADER_CONTROL, kStPsShader, ~0u);
    mark(mmDB_SHADER_CONTROL, kStPsShader, ~0u);
    mark(mmSPI_INPUT_Z, kStPsShader, ~0u);
    mark(mmSPI_INTERP_CONTROL_0, kStPsShader, 1u << 1);
    mark(uint32(REGADDR::CB_COLOR_CONTROL), kStPsShader, ~0u);
    mark(uint32(REGADDR::CB_TARGET_MASK), kStPsShader, ~0u);
    for (uint32 i = 0; i < 8; ++i) mark(mmCB_COLOR0_INFO + i, kStPsShader, ~0u);
}

static inline void note_vk_stage_change(uint32 reg, uint32 old, uint32 value) {
    const uint8_t tag = g_vk_stage_tag[reg];
    if (!tag) return;
    if (((old ^ value) & g_vk_stage_mask[reg]) == 0) return;
    if (tag & kStVsShader) ++g_vk_vs_shader_gen;
    if (tag & kStPsShader) ++g_vk_ps_shader_gen;
}

// shader_irrelevant_reg (register_class.h); WWHD_VK_SHADER_ADDRESS_MEMO=1 (Vulkan) adds the texture
// address words, which bind_stage resolves freshly
static bool shader_address_memo() {
#ifdef WWHD_HAS_VULKAN
    static const bool addressMemo = [] {
        const char* e = getenv("WWHD_VK_SHADER_ADDRESS_MEMO");
        return render::vulkan() && e && !strcmp(e, "1");
    }();
    return addressMemo;
#else
    return false;
#endif
}
static ShaderKeyDirtyStats shaderKeyDirtyStats;

// register state groups (state_groups.h): the continued-draw fast path of the Vulkan renderer
uint64_t g_full_state_version = 1;
uint32_t g_dirty_groups = 0;
static inline void note_full_state_change() {
    g_dirty_groups |= 1u << kSgOther;
    ++g_full_state_version;
}
ShaderKeyDirtyStats shader_key_dirty_stats() { return shaderKeyDirtyStats; }

// which register changes count for the shader key (backend_hooks.h), picked once the renderer runs
static ShaderKeyMask shader_key_mask() {
    static const ShaderKeyMask keyMask = pick_shader_key_mask(render::g_backend);
    return keyMask;
}

// ---------------------------------------------------------------- register classes
// register_class.h: per-register tables built on the first register command (the renderer is
// chosen by then), with the switches the apply paths read, so they are not looked up per write
static RegisterClasses g_reg_classes;
static const uint8* const g_reg_class = g_reg_classes.cls;
static ShaderKeyBits g_key_bits;     // shader_key_mask(): set-context restore and bulk writes
static ShaderKeyBits g_vk_key_bits;  // vulkan_shader_key_mask with WWHD_VK_SHADER_KEY_DIRTY=1: small writes
static bool g_reg_tables_ready = false;
static bool g_fused_small = false;    // Vulkan: the per-word path for writes of up to 16 words
static bool g_key_dirty = false;      // WWHD_VK_SHADER_KEY_DIRTY=1
static bool g_collect_stats = false;  // WWHD_VK_STATS (Vulkan)
static bool g_classify = false;       // render-thread profiler on (rprof::enabled(); updated at each swap)

static void forward_check_start();
static void build_reg_tables() {
    // the draw classifier's buffer/constant class also takes the dynamic words (prof_fast_or_dynamic)
    g_reg_classes.build(shader_address_memo(),
                        [](uint32 r) { return prof_fast_or_dynamic(rprof::fast_class_reg(r), r); });
    g_classify = rprof::enabled();
    const bool metal = render::g_backend && render::g_backend->api == render::Api::Metal;
    const char* e = getenv(metal ? "WWHD_MTL_FUSE_SMALL_REGS" : "WWHD_VK_FUSE_SMALL_REGS");
    if (render::vulkan() || metal) g_fused_small = !e || !*e || strcmp(e, "0") != 0;
#ifdef WWHD_HAS_VULKAN
    const char* d = getenv("WWHD_VK_SHADER_KEY_DIRTY");
    g_key_dirty = d && !strcmp(d, "1");
    g_collect_stats = render::vulkan() && getenv("WWHD_VK_STATS") != nullptr;
    if (g_key_dirty) g_vk_key_bits.build(vulkan_shader_key_mask);
#endif
    g_key_bits.build(shader_key_mask());
    build_vk_stage_tables();
    g_reg_tables_ready = true;
    forward_check_start();
}
static inline void ensure_reg_tables() {
    if (__builtin_expect(!g_reg_tables_ready, 0)) build_reg_tables();
}

static inline void note_state_change(uint8 cls, uint32 old, uint32 value) {
    const uint32 g = state_group_change(cls & kRcGroup, old, value);
    g_dirty_groups |= 1u << g;
    g_full_state_version += !((kSgContinuedMask >> g) & 1);
}
static inline void classify_reg(uint8 cls, uint32 reg) {  // render-thread profiler's draw classifier
    if (cls & kRcProfFast) rprof::g_reg_dirty |= 1;
    else rprof::note_other_reg(reg);
}

// register writes copy a few words mostly (display lists set registers in groups of 1-7): short
// ones are copied inline instead of calling memcpy
static inline void copy_words(uint32* d, const uint32* v, uint32 n) {
    if (n > 8) {
        memcpy(d, v, n * 4);
        return;
    }
    for (uint32 i = 0; i < n; ++i) d[i] = v[i];
}

static void apply_small_regs(uint32 first, const uint32* v, uint32 n) {
    const bool keyDirty = g_key_dirty, collectStats = g_collect_stats, classify = g_classify;
    bool changed = false, baselineBump = false, actualBump = false;
    uint64_t maskedWords = 0;
    for (uint32 i = 0; i < n; ++i) {
        const uint32 reg = first + i, value = v[i], old = g_regs[reg];
        if (old != value) {
            const uint8 cls = g_reg_class[reg];
            changed = true;
#ifdef WWHD_NATIVE_DRAW
            native_draw::journal(reg, old);
#endif
            note_state_change(cls, old, value);
            note_vk_stage_change(reg, old, value);
            if (classify) classify_reg(cls, reg);
            if ((collectStats || !actualBump) && !(cls & kRcShaderIrrelevant)) {
                baselineBump = true;
                if (keyDirty && !g_vk_key_bits.changed(reg, old, value)) {
                    if (collectStats) ++maskedWords;
                } else actualBump = true;
            }
            if (reg == uint32(REGADDR::VGT_PRIMITIVE_TYPE)) g_shadow_prim = value;
            g_regs[reg] = value;
        }
    }
    // Mirror immediately only while shadow is eager (after OP_SETUP_CONTEXT / ss_load until set_context).
    if (g_shadow && !g_shadow_lazy) copy_words(&g_shadow[first], v, n);
#ifdef WWHD_NATIVE_DRAW
    // (inside the checked register ranges of the packet drawn last: its next instance compares them; such a write bumps
    // neither the epoch nor the journal's count, so the journal's epoch == journalled bumps rule holds)
    const bool bump = changed && !native_draw::checked_regs(first, n);
    native_draw::g_epoch += bump;
    native_draw::g_journalBumps += bump;
#endif
    if (actualBump) ++g_shader_state_gen;
    if (changed && collectStats) {
        ++shaderKeyDirtyStats.changedBatches;
        shaderKeyDirtyStats.baselineWouldBumps += baselineBump;
        shaderKeyDirtyStats.actualBumps += actualBump;
        shaderKeyDirtyStats.avoidedBumps += baselineBump && !actualBump;
        shaderKeyDirtyStats.maskedWords += maskedWords;
    }
}

// WWHD_GX2_FORWARD_CHECK=1 (register_forward.h): the check sink, set at the first register command
static void forward_check_start() {
    static const bool on = [] { const char* e = getenv("WWHD_GX2_FORWARD_CHECK"); return e && !strcmp(e, "1"); }();
    if (!on || forward::g_check) return;
    static forward::CheckSink sink;
    sink.copy.assign(g_regs, g_regs + kNumRegs);
    forward::g_check = &sink;
    forward::set_sink(&sink);
    LOG("[gx2 forward check] on");
}
static void forward_check_draw() {
    auto& c = *forward::g_check;
    ++c.draws;
    if (!memcmp(c.copy.data(), g_regs, sizeof g_regs)) {
        if (c.draws % 100000 == 0) LOG("[gx2 forward check] %llu draws, %llu with differences", (unsigned long long)c.draws, (unsigned long long)c.mismatchDraws);
        return;
    }
    if (c.mismatchDraws++ < 16)
        for (uint32 i = 0, said = 0; i < kNumRegs && said < 8; ++i)
            if (c.copy[i] != g_regs[i]) {
                LOG("[gx2 forward check] draw %llu: register %04X forwarded %08X, file %08X", (unsigned long long)c.draws, i, c.copy[i], g_regs[i]);
                ++said;
            }
    c.copy.assign(g_regs, g_regs + kNumRegs);  // (each difference once)
}
// the draw's own write (the Vulkan draw() sets the primitive type in the file it is given): a draw thread makes it in
// its copy itself, so the check copy takes it as the draw left it
static void forward_check_drawn() {
    const uint32 r = uint32(REGADDR::VGT_PRIMITIVE_TYPE);
    forward::g_check->copy[r] = g_regs[r];
}
static void apply_regs_now(uint32 first, const uint32* v, uint32 n);
// every register command's write; a draw thread's copy gets it too while one runs (register_forward.h)
static void apply_regs_plain(uint32 first, const uint32* v, uint32 n) {
    if (first >= kNumRegs || n > kNumRegs - first) return;
#ifdef WWHD_DECOMP_FAST
    static_assert(cheapib::kB1Alu0 == mmSQ_ALU_CONSTANT0_0, "cheapib b1: ALU constant base");
    CHEAPIB_B1_ALU_WRITTEN(first, n)  // (cheapib b1: every register a captured call writes, ALU constants included)
#endif
    apply_regs_now(first, v, n);
    forward::note(first, &g_regs[first], n);
}
#if WWHD_ONLINE
// ---- see-through draws (OP_SEE_THROUGH): while on, the colour target 0's blend is forced to constant alpha x source
// + (1 - constant alpha) x destination (the destination's alpha kept); what the game writes to those registers
// meanwhile is kept and put back when it ends. The registers: CB_COLOR_CONTROL (its blend mask, target 0),
// CB_BLEND0_CONTROL, CB_BLEND_ALPHA.
static bool g_see = false;
static uint32 g_see_alpha = 0;
static uint32 g_see_want[3];
static const uint32 kSeeRegs[3] = {REGADDR::CB_COLOR_CONTROL, REGADDR::CB_BLEND0_CONTROL, REGADDR::CB_BLEND_RED + 3};
static void apply_regs_plain(uint32 first, const uint32* v, uint32 n);
static uint32 see_forced(int k, uint32 want) {
    if (k == 0) return want | (1u << 8);  // (BLEND_MASK bits 8..15: target 0 blends)
    if (k == 2) return g_see_alpha;
    using BF = LATTE_CB_BLENDN_CONTROL::E_BLENDFACTOR;
    using CF = LATTE_CB_BLENDN_CONTROL::E_COMBINEFUNC;
    LATTE_CB_BLENDN_CONTROL r;
    r.set_COLOR_SRCBLEND(BF::BLEND_CONST_ALPHA).set_COLOR_DSTBLEND(BF::BLEND_ONE_MINUS_CONST_ALPHA);
    r.set_COLOR_COMB_FCN(CF::DST_PLUS_SRC).set_SEPARATE_ALPHA_BLEND(true);
    r.set_ALPHA_SRCBLEND(BF::BLEND_ZERO).set_ALPHA_DSTBLEND(BF::BLEND_ONE).set_ALPHA_COMB_FCN(CF::DST_PLUS_SRC);
    return r.getRawValue();
}
static void see_through(uint32 alpha_bits) {
    if (alpha_bits && !g_see) for (int k = 0; k < 3; k++) g_see_want[k] = g_regs[kSeeRegs[k]];
    const bool was = g_see;
    g_see = alpha_bits != 0, g_see_alpha = alpha_bits;
    for (int k = 0; k < 3; k++) {
        if (!g_see && !was) break;
        const uint32 v = g_see ? see_forced(k, g_see_want[k]) : g_see_want[k];
        apply_regs_plain(kSeeRegs[k], &v, 1);
    }
}

static void apply_regs(uint32 first, const uint32* v, uint32 n) {
    // (the three lie between CB_BLEND_RED + 3, 0xA108, and CB_COLOR_CONTROL, 0xA202)
    if (g_see && first <= (uint32)REGADDR::CB_COLOR_CONTROL && first + n > (uint32)REGADDR::CB_BLEND_RED + 3 && first < kNumRegs &&
        n <= kNumRegs - first) {
        std::vector<uint32> tmp(v, v + n);
        for (int k = 0; k < 3; k++)
            if (kSeeRegs[k] >= first && kSeeRegs[k] < first + n)
                g_see_want[k] = tmp[kSeeRegs[k] - first], tmp[kSeeRegs[k] - first] = see_forced(k, g_see_want[k]);
        return apply_regs_plain(first, tmp.data(), n);
    }
    apply_regs_plain(first, v, n);
}
#else
static void apply_regs(uint32 first, const uint32* v, uint32 n) { apply_regs_plain(first, v, n); }
#endif
static void apply_regs_now(uint32 first, const uint32* v, uint32 n) {
    ensure_reg_tables();
    g_register_blocks.touch(first, n);
    // ALU constants (uniform registers, most of the register traffic): continued state (one dirty
    // group), shader-irrelevant, a buffer/constant word for the draw classifier; nothing else to
    // decide per word. (Not with WWHD_VK_STATS, which counts these batches too.)
    if (first >= mmSQ_ALU_CONSTANT0_0 && first + n <= mmSQ_ALU_CONSTANT0_0 + 0x1000 && !g_collect_stats) {
        uint32* d = &g_regs[first];
        if (memcmp(d, v, n * 4) != 0) {
#ifdef WWHD_NATIVE_DRAW
            // (inside the declared instance register ranges of the packet drawn last: its next instance patches them)
            if (!native_draw::instance_regs(first - mmSQ_ALU_CONSTANT0_0, n)) ++native_draw::g_epoch;
#endif
            g_dirty_groups |= 1u << kSgAluConst;
            if (g_classify) rprof::g_reg_dirty |= 1;
            copy_words(d, v, n);
        }
        if (g_shadow && !g_shadow_lazy) copy_words(&g_shadow[first], v, n);
        return;
    }
    // Uniform blocks (7 words: addr, size-1, constants...): continued state, shader-irrelevant, prof-fast.
    if (n == 7 && !g_collect_stats &&
        ((first >= mmSQ_VTX_UNIFORM_BLOCK_START && first + 7 <= mmSQ_VTX_UNIFORM_BLOCK_START + 7 * 16) ||
         (first >= mmSQ_PS_UNIFORM_BLOCK_START && first + 7 <= mmSQ_PS_UNIFORM_BLOCK_START + 7 * 16))) {
        uint32* d = &g_regs[first];
        if (d[0] != v[0] || d[1] != v[1] || d[2] != v[2] || d[3] != v[3] ||
            d[4] != v[4] || d[5] != v[5] || d[6] != v[6]) {
#ifdef WWHD_NATIVE_DRAW
            for (uint32 i = 0; i < 7; ++i)
                if (d[i] != v[i]) native_draw::journal(first + i, d[i]);
            const bool bump = !native_draw::checked_regs(first, 7);
            native_draw::g_epoch += bump;
            native_draw::g_journalBumps += bump;
#endif
            g_dirty_groups |= 1u << kSgUniformBlock;
            if (g_classify) rprof::g_reg_dirty |= 1;
            for (uint32 i = 0; i < 7; ++i) d[i] = v[i];
        }
        if (g_shadow && !g_shadow_lazy)
            for (uint32 i = 0; i < 7; ++i) g_shadow[first + i] = v[i];
        return;
    }
    if (g_fused_small && n <= 16) {
        apply_small_regs(first, v, n);
        return;
    }
    if (memcmp(&g_regs[first], v, n * 4) != 0) {
#ifdef WWHD_NATIVE_DRAW
        if (!native_draw::checked_regs(first, n)) {  // (as apply_small_regs)
            ++native_draw::g_epoch;
            ++native_draw::g_journalBumps;
        }
#endif
        const bool classify = g_classify;
        for (uint32 i = 0; i < n; i++)
            if (g_regs[first + i] != v[i]) {
                const uint8 cls = g_reg_class[first + i];
#ifdef WWHD_NATIVE_DRAW
                native_draw::journal(first + i, g_regs[first + i]);
#endif
                note_state_change(cls, g_regs[first + i], v[i]);
                note_vk_stage_change(first + i, g_regs[first + i], v[i]);
                if (first + i == uint32(REGADDR::VGT_PRIMITIVE_TYPE)) g_shadow_prim = v[i];
                if (classify) classify_reg(cls, first + i);
            }
        const bool collectStats = g_collect_stats;
        if(!g_key_bits.bits.empty() || collectStats) {
            bool baselineBump = false, actualBump = false;
            uint64_t maskedWords = 0;
            for(uint32 i = 0; i < n; ++i) {
                uint32 reg = first + i;
                if(g_regs[reg] == v[i] || (g_reg_class[reg] & kRcShaderIrrelevant)) continue;
                baselineBump = true;
                if(!g_key_bits.changed(reg, g_regs[reg], v[i])) {
                    if(collectStats) ++maskedWords;
                } else actualBump = true;
                if(actualBump && !collectStats) break;
            }
            if(actualBump) ++g_shader_state_gen;
            if(collectStats) {
                ++shaderKeyDirtyStats.changedBatches;
                shaderKeyDirtyStats.baselineWouldBumps += baselineBump;
                shaderKeyDirtyStats.actualBumps += actualBump;
                shaderKeyDirtyStats.avoidedBumps += baselineBump && !actualBump;
                shaderKeyDirtyStats.maskedWords += maskedWords;
            }
        } else
        for (uint32 i = 0; i < n; i++)
            if (g_regs[first + i] != v[i] && !(g_reg_class[first + i] & kRcShaderIrrelevant)) { g_shader_state_gen++; break; }
        memcpy(&g_regs[first], v, n * 4);
    }
    if (g_shadow && !g_shadow_lazy) memcpy(&g_shadow[first], v, n * 4);
}

// ---------------------------------------------------------------- display list recording
// Display lists being recorded: one slot per recording thread, found by the thread's identity (its
// thread pointer where there is one) instead of a thread_local, which cost a TLS lookup on every
// emit of every thread (in a dlopened library, as on Android, a call into the TLS resolver). A slot
// is written only by its owner; an emit while no thread records skips the scan. The owners sit
// apart from the positions, which the recording thread advances per command. Idea from the
// GreenNaugahyde Android fork (v0.9.5).
struct alignas(64) Recording {
    uint32 start = 0, pos = 0, end = 0;
    uint32 dropped = 0;  // bytes of commands that didn't fit (said once, when the list ends)
};
constexpr int kMaxRecorders = 64;
alignas(64) static std::atomic<uintptr_t> g_rec_owner[kMaxRecorders];
static Recording g_recs[kMaxRecorders];
alignas(64) static std::atomic<int> g_recording{0};  // slots in use
static std::atomic<int> g_rec_slots{0};               // slots ever claimed (the scan's end)
static inline uintptr_t self_id() { return thread_identity(); }
static inline Recording* find_rec(uintptr_t id) {
    for (int i = 0, n = g_rec_slots.load(std::memory_order_relaxed); i < n; i++)
        if (g_rec_owner[i].load(std::memory_order_relaxed) == id) return &g_recs[i];
    return nullptr;
}
static inline Recording* recording() {
    if (!g_recording.load(std::memory_order_relaxed)) return nullptr;
    return find_rec(self_id());
}
static Recording* claim_rec() {
    const uintptr_t id = self_id();
    if (Recording* r = find_rec(id)) return r;
    for (int i = 0; i < kMaxRecorders; i++) {
        uintptr_t free = 0;
        if (g_rec_owner[i].compare_exchange_strong(free, id)) {
            int n = g_rec_slots.load();
            while (n < i + 1 && !g_rec_slots.compare_exchange_weak(n, i + 1)) {}
            g_recording++;
            return &g_recs[i];
        }
    }
    LOG("[gx2] too many threads recording display lists");
    return nullptr;
}
static void release_rec(Recording* r) {
    *r = Recording{};
    g_rec_owner[r - g_recs].store(0);
    g_recording--;
}
// a display list is being recorded on this thread
bool recording_display_list() {
    const Recording* rec = recording();
    return rec && rec->start;
}
// a command that does not fit: dropped, counted for the line at GX2EndDisplayList
static void record_overflow(Recording* rec, uint32 bytes) {
    if (!rec->dropped) {
        static std::atomic<unsigned> full{0};
        if (full.fetch_add(1) < 8) LOG("[gx2] display list at %08X (%u bytes) is full; its further commands are dropped", rec->start, rec->end - rec->start);
    }
    rec->dropped += bytes;  // the total is said at GX2EndDisplayList (a line per command filled the disk)
}

static void execute_one(Op op, const uint32* p, uint32 n);
// draw runs (draw_runs.h; WWHD_VK_BATCH_RUNS, WWHD_VK_INDEX_RUNS; on by default in the normal build, =0 turns one off)
#include "draw_runs.h"
bool draw_runs::hold_allowed() {
#ifdef WWHD_NATIVE_DRAW
    // (a J3D draw's name or a described J3D draw waiting for the site's draw belongs to the next draw alone)
    if (native_draw::g_j3dKey || native_draw::j3ddesc::g_pending) return false;
#endif
    return true;
}

// ---------------------------------------------------------------- submitted uniform blocks
// (submitted_uniforms.h) WWHD_GX2_SUBMITTED_UNIFORMS=0 turns it off: draws in display lists then read
// uniform blocks from guest memory whenever the render thread executes them (the old behaviour).
static bool submitted_uniforms_on() {
    static const bool on = [] {
        const char* e = getenv("WWHD_GX2_SUBMITTED_UNIFORMS");
        const bool v = !e || atoi(e) != 0;
        LOG("[gx2] display-list uniform blocks: %s", v ? "as submitted (default)" : "read when executed (WWHD_GX2_SUBMITTED_UNIFORMS=0)");
        return v;
    }();
    return on;
}
static submitted::DisplayListIndex g_dl_index;
// per recording slot: the blocks bound and lists called while recording
static std::vector<submitted::Range> g_rec_blocks[kMaxRecorders];
static std::vector<uint32> g_rec_calls[kMaxRecorders];
static std::mutex g_snap_mutex;
static std::vector<submitted::Snapshot*> g_snap_free;
static uint64_t g_snap_ids = 0;  // submitting thread (the game's GX2 thread)
static submitted::Snapshot* g_snap_active = nullptr;  // render thread

void note_uniform_block(uint32 addr, uint32 size) {
    if (!submitted_uniforms_on()) return;
    if (Recording* rec = recording(); rec && rec->start) g_rec_blocks[rec - g_recs].push_back({addr, size});
}
const uint8_t* submitted_uniform_block(uint32 addr, uint32 size) {
    return g_snap_active ? g_snap_active->find(addr, size) : nullptr;
}
const uint8_t* submitted_uniform_block_indexed(uint32 addr, uint32 size, uint32* indexOut) {
    return g_snap_active ? g_snap_active->find_indexed(addr, size, indexOut) : nullptr;
}
bool submitted_uniforms_active() { return g_snap_active != nullptr; }
uint64_t submitted_uniforms_id() { return g_snap_active ? g_snap_active->id() : 0; }
#ifdef WWHD_DECOMP_FAST
bool submitted_uniform_covers(uint32 addr, uint32 size) { return g_snap_active && g_snap_active->covers(addr, size); }  // (drawoff)
#endif
static bool snapshot_readable(uint32 addr, uint32 size) {
    const uint64_t end = uint64_t(addr) + size + submitted::Snapshot::kTail;
    auto in = [&](uint64_t lo, uint64_t hi) { return addr >= lo && end <= hi; };
    return in(mem::kMem2Start, mem::kMem2End) || in(mem::kRuntimeStart, mem::kRuntimeEnd) ||
           in(mem::kMem1, uint64_t(mem::kMem1) + mem::kMem1Size) || in(mem::kFgBucket, uint64_t(mem::kFgBucket) + mem::kFgBucketSize);
}
// a display-list call from the command stream: its blocks as they are now go with it
static submitted::Snapshot* submit_snapshot(uint32 list, uint32 size) {
    if (!submitted_uniforms_on()) return nullptr;
    static thread_local std::vector<submitted::Range> ranges;
    ranges.clear();
    if (!g_dl_index.blocks(list, size, ranges) || ranges.empty()) return nullptr;
    submitted::Snapshot* s = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_snap_mutex);
        if (!g_snap_free.empty()) { s = g_snap_free.back(); g_snap_free.pop_back(); }
    }
    if (!s) s = new submitted::Snapshot;
    const size_t bytes = s->build(++g_snap_ids, ranges, [](uint32 a) { return (const uint8_t*)mem::ptr(a); }, snapshot_readable);
    // debug: WWHD_GX2_SUBMITTED_STATS=1 logs the copies made, every 1000 submissions
    static const bool stats = getenv("WWHD_GX2_SUBMITTED_STATS") != nullptr;
    if (stats) {
        static uint64_t blocks = 0, total = 0;
        blocks += s->blocks();
        total += bytes;
        if (g_snap_ids % 1000 == 0) {
            LOG("[gx2] submitted uniforms: %llu submissions, last 1000: %.1f blocks and %.1f KB each; %zu lists indexed",
                (unsigned long long)g_snap_ids, blocks / 1000.0, total / 1000.0 / 1024, g_dl_index.size());
            blocks = total = 0;
        }
    }
    return s;
}
#ifdef WWHD_DECOMP_FAST
static auto ib_readable = [](uint32 a, uint32 n) { return snapshot_readable(a, n); };
const submitted::Snapshot* active_snapshot() { return g_snap_active; }  // (render thread; cheapib b1)
void apply_alu_regs(uint32_t first, const uint32_t* values, uint32_t count) { apply_regs(first, values, count); }
void activate_context(uint32_t ctx) {
    if (!ctx) { g_shadow = nullptr; return; }
    auto it = g_contexts.find(ctx);
    g_shadow = it == g_contexts.end() ? nullptr : it->second.data();
}
#endif
static void set_active_snapshot(submitted::Snapshot* s) {  // render thread
    if (g_snap_active) {
        std::lock_guard<std::mutex> lk(g_snap_mutex);
        g_snap_free.push_back(g_snap_active);
    }
    g_snap_active = s;
}

// ---------------------------------------------------------------- render thread
// Like the real GPU, command execution runs asynchronously to the game: GX2 calls append to a
// queue that a render thread turns into Metal work. WWHD_NO_RENDER_THREAD=1 executes inline.
static const bool g_render_thread = getenv("WWHD_NO_RENDER_THREAD") == nullptr;
// never destroyed (no_destroy.h): the detached render thread waits on g_q_cv (with no timeout while idle) and uses the
// queue until the process ends, also when it leaves through std::exit (the game's exit(), its main thread returning)
static NoDestroy<std::mutex> g_q_mutex_store;
static std::mutex& g_q_mutex = g_q_mutex_store.value;
static NoDestroy<std::condition_variable> g_q_cv_store, g_q_done_cv_store;
static std::condition_variable& g_q_cv = g_q_cv_store.value;
static std::condition_variable& g_q_done_cv = g_q_done_cv_store.value;
static NoDestroy<std::vector<uint32>> g_q_pending_store, g_q_work_store;
static std::vector<uint32>& g_q_pending = g_q_pending_store.value;
static std::vector<uint32>& g_q_work = g_q_work_store.value;
static bool g_q_waiting = false;
static uint64_t g_fence_issued = 0, g_fence_done = 0;

#ifdef __ANDROID__
static bool g_trim_when_idle = false;  // g_q_mutex
void wake_for_background_trim() {
    if (!g_paused.load()) return;
    std::lock_guard lk(g_q_mutex);
    g_trim_when_idle = true;
    g_q_cv.notify_one();
}
#else
static constexpr bool g_trim_when_idle = false;
#endif

static int64_t steady_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
static void render_thread_main() {
    host::set_thread_name("GX2 render");
    // the game thread waits at its swap for depth-peek answers: wake this thread's command wait so it
    // retires the copies (gfx/depth_peek.h)
    gfx::depth_peek::set_render_wake([] { { std::lock_guard<std::mutex> lk(g_q_mutex); } g_q_cv.notify_all(); });
    if (!r5_slow_render::apply("GX2 render")) host::boost_thread_priority();
    perf_hint::add_current_thread();
    thread_sampler::add_current_thread("render");
    for (;;) {
        {
            std::unique_lock<std::mutex> lk(g_q_mutex);
            g_q_waiting = true;
            if (g_q_pending.empty()) {
#ifdef WWHD_VK_SMOOTH
                const gfxvk::frame_breakdown::Scope idlePart(gfxvk::frame_breakdown::Idle);  // (gfx/vulkan/frame_breakdown.h)
#endif
                const uint64_t idle = rprof::enabled() ? rprof::now_ns() : 0;
                // even frame delivery: a held frame is presented at its time while no commands come
                // (a timed wait wakes up to a millisecond late: it ends 0.3 ms early, the rest yields)
                for (int64_t due; g_q_pending.empty() && !render_gate::closed() && (due = render::present_due()) != 0;) {
                    const int64_t now = steady_ns();
                    if (now < due - 300'000) {
                        g_q_cv.wait_until(lk, std::chrono::steady_clock::time_point(std::chrono::nanoseconds(due - 300'000)));
                        continue;
                    }
                    if (now < due) {
                        lk.unlock();
                        std::this_thread::yield();
                        lk.lock();
                        continue;
                    }
                    lk.unlock();
                    {
                        std::lock_guard<std::recursive_mutex> ex(g_exec_mutex);
                        render::with_autorelease_pool([] { render::service_present(); });
                    }
                    lk.lock();
                }
                // the game waits at its swap for depth-peek answers: retire their copy now (depth_peek.h)
                while (g_q_pending.empty() && !render_gate::closed() && gfx::depth_peek::wanted()) {
                    lk.unlock();
                    {
                        std::lock_guard<std::recursive_mutex> ex(g_exec_mutex);
                        render::with_autorelease_pool([] { render::peek_retire(); });
                    }
                    lk.lock();
                    if (gfx::depth_peek::wanted()) g_q_cv.wait_for(lk, std::chrono::microseconds(200));
                }
                g_q_cv.wait(lk, [] { return !g_q_pending.empty() ||
                    (!render_gate::closed() && (g_trim_when_idle || gfx::depth_peek::wanted())); });
#ifdef __ANDROID__
                if (g_q_pending.empty() && g_trim_when_idle) {
                    g_trim_when_idle = false;
                    lk.unlock();
                    std::lock_guard ex(g_exec_mutex);
                    if (g_paused.load() && !render_gate::closed()) {
                        gfxvk::trim_memory_step();
                        // No next frame will retire the images queued by the trim while paused.
                        gfxvk::flush();
                    }
                    continue;
                }
#endif
                if (g_q_pending.empty()) { lk.unlock(); continue; }  // woken for depth-peek answers: retire them
                if (idle) rprof::add_idle(rprof::now_ns() - idle);
            }
            g_q_waiting = false;
            g_q_work.swap(g_q_pending);
        }
        {
            std::lock_guard<std::recursive_mutex> lk(g_exec_mutex);
            render::with_autorelease_pool([] {
                execute(g_q_work.data(), (uint32)g_q_work.size());
#ifdef WWHD_NATIVE_DRAW
                native_draw::flush_mdi();  // (the chunk's collected multi-draw batch: nothing outside the commands records it)
                native_draw::flush_batch();  // (the chunk's collected shader-rewrite batch: nothing outside the commands records it)
                native_draw::j3ddesc::d1::foreign();  // (J3D described draws' run: every reader outside the commands sees it)
#endif
            });
        }
        g_q_work.clear();
    }
}

static void start_render_thread() {
    static std::once_flag once;
    std::call_once(once, [] { std::thread([] { exception_report::boundary("GX2 render thread", render_thread_main); }).detach(); });
}
static void enqueue(Op op, const uint32* payload, uint32 n) {
#ifdef WWHD_DECOMP_FAST
    if (cheapib::drop_op(op)) return;
    ib_census::top(op, payload, n, ib_readable);
#endif
    start_render_thread();
    std::lock_guard<std::mutex> lk(g_q_mutex);
    g_q_pending.push_back(op | (n << 8));
    g_q_pending.insert(g_q_pending.end(), payload, payload + n);
    if (g_q_waiting) g_q_cv.notify_one();
}
static void enqueue_regs(uint32 first, const uint32* values, uint32 count) {  // OP_SET_REGS {first, values...}
#ifdef WWHD_DECOMP_FAST
    if (cheapib::drop_op(OP_SET_REGS)) return;
    ib_census::top_regs(first, values, count, ib_readable);
#endif
    start_render_thread();
    std::lock_guard<std::mutex> lk(g_q_mutex);
    g_q_pending.push_back(OP_SET_REGS | ((count + 1) << 8));
    g_q_pending.push_back(first);
    g_q_pending.insert(g_q_pending.end(), values, values + count);
    if (g_q_waiting) g_q_cv.notify_one();
}

// block the game thread until the render thread has executed everything queued so far
// debug: WWHD_SYNC_STATS=1 logs, every 5 s, how often each caller waited for the render thread to
// catch up (render_sync) and for how long
enum SyncSite { kSyncShutdown, kSyncFlip, kSyncDrawDone, kSyncVsyncUncapped, kSyncVsyncFlip, kSyncSaveState, kSyncCopySurface, kSyncSites };
static void sync_stat(int site, std::chrono::steady_clock::duration waited) {
    static const bool on = getenv("WWHD_SYNC_STATS") != nullptr;
    if (!on) return;
    static std::mutex mu;
    static uint64_t count[kSyncSites], ns[kSyncSites];
    static auto t0 = std::chrono::steady_clock::now();
    std::lock_guard<std::mutex> lk(mu);
    count[site]++;
    ns[site] += std::chrono::duration_cast<std::chrono::nanoseconds>(waited).count();
    const auto now = std::chrono::steady_clock::now();
    if (now - t0 < std::chrono::seconds(5)) return;
    const double secs = std::chrono::duration<double>(now - t0).count();
    static const char* names[kSyncSites] = {"shutdown", "flip", "DrawDone", "vsync-uncapped", "vsync-flip", "savestate", "CopySurface"};
    char buf[400];
    int k = snprintf(buf, sizeof buf, "[gx2] render_sync per second:");
    for (int i = 0; i < kSyncSites; i++)
        if (count[i]) k += snprintf(buf + k, sizeof buf - k, " %s %.1f x %.2f ms", names[i], count[i] / secs, ns[i] / 1e6 / count[i]);
    LOG("%s", buf);
    memset(count, 0, sizeof count); memset(ns, 0, sizeof ns);
    t0 = now;
}
static void render_sync(int site = kSyncShutdown) {
    if (!g_render_thread) return;
    const auto started = std::chrono::steady_clock::now();
    struct Done {
        int site;
        std::chrono::steady_clock::time_point t;
        ~Done() {
            const auto waited = std::chrono::steady_clock::now() - t;
            sync_stat(site, waited);
#ifdef WWHD_VK_SMOOTH
            if (gfxvk::frame_breakdown::enabled()) {  // (gfx/vulkan/frame_breakdown.h)
                const auto end = std::chrono::steady_clock::now();
                gfxvk::frame_breakdown::game_wait(site, int64_t(std::chrono::duration_cast<std::chrono::nanoseconds>((end - waited).time_since_epoch()).count()),
                                                  int64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(end.time_since_epoch()).count()));
            }
#endif
            if (rprof::enabled())
                rprof::add_sync(site == kSyncDrawDone ? rprof::kSyncDrawDone : site == kSyncCopySurface ? rprof::kSyncCopySurface
                                : site == kSyncFlip || site == kSyncVsyncFlip ? rprof::kSyncFlip : rprof::kSyncOther,
                                (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(waited).count());
        }
    } done{site, started};
    uint64_t id;
    {
        std::lock_guard<std::mutex> lk(g_q_mutex);
        id = ++g_fence_issued;
    }
    uint32 w = (uint32)id;
    enqueue(OP_FENCE, &w, 1);
    std::unique_lock<std::mutex> lk(g_q_mutex);
    g_q_done_cv.wait(lk, [&] { return g_fence_done >= id; });
}
#ifdef WWHD_DECOMP_FAST
// drawoff (drawoff/drawoff.h): render_sync in two halves, the fence now and the wait later (as a DrawDone wait)
uint64_t drawoff_fence() {
    if (!g_render_thread) return 0;
    uint64_t id;
    {
        std::lock_guard<std::mutex> lk(g_q_mutex);
        id = ++g_fence_issued;
    }
    uint32 w = (uint32)id;
    enqueue(OP_FENCE, &w, 1);
    return id;
}
bool drawoff_fence_done(uint64_t id) {
    std::lock_guard<std::mutex> lk(g_q_mutex);
    return g_fence_done >= id;
}
void drawoff_wait(uint64_t id) {
    if (!g_render_thread || !id) return;
    BlockingScope b;
    const auto t = std::chrono::steady_clock::now();
    {
        std::unique_lock<std::mutex> lk(g_q_mutex);
        g_q_done_cv.wait(lk, [&] { return g_fence_done >= id; });
    }
    const auto waited = std::chrono::steady_clock::now() - t;
    sync_stat(kSyncDrawDone, waited);
#ifdef WWHD_VK_SMOOTH
    if (gfxvk::frame_breakdown::enabled()) {  // (gfx/vulkan/frame_breakdown.h)
        const auto end = std::chrono::steady_clock::now();
        gfxvk::frame_breakdown::game_wait(kSyncDrawDone, int64_t(std::chrono::duration_cast<std::chrono::nanoseconds>((end - waited).time_since_epoch()).count()),
                                          int64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(end.time_since_epoch()).count()));
    }
#endif
    if (rprof::enabled())
        rprof::add_sync(rprof::kSyncDrawDone, (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(waited).count());
}
#endif

std::string (*g_draw_context_provider)() = nullptr;
static std::mutex g_draw_context_mutex;
static std::vector<std::string> g_draw_context_texts{"-"};
static std::unordered_map<std::string, uint32_t> g_draw_context_ids;
static std::atomic<uint32_t> g_draw_context{0};
std::string current_draw_context() {
    std::lock_guard<std::mutex> lk(g_draw_context_mutex);
    const uint32_t id = g_draw_context.load(std::memory_order_relaxed);
    return id < g_draw_context_texts.size() ? g_draw_context_texts[id] : "-";
}
void emit(Op op, const uint32* payload, uint32 n) {
#ifdef WWHD_NATIVE_DRAW
    // a J3D description being defined (native_j3d_desc.h): the bind callees' commands are captured, never emitted
    if (native_draw::j3ddesc::t_capturing && native_draw::j3ddesc::capture(op, payload, n)) return;
#endif
    static thread_local bool describing = false;
    if (g_draw_context_provider && !describing && (op == OP_DRAW || op == OP_DRAW_INDEXED || op == OP_CALL) &&
        !(recording() && recording()->start)) {
        describing = true;
        const std::string text = g_draw_context_provider();
        uint32 id;
        {
            std::lock_guard<std::mutex> lk(g_draw_context_mutex);
            auto [it, fresh] = g_draw_context_ids.try_emplace(text, uint32_t(g_draw_context_texts.size()));
            if (fresh) g_draw_context_texts.push_back(text);
            id = it->second;
        }
        emit(OP_DEBUG_CONTEXT, &id, 1);
        describing = false;
    }
    if (Recording* rec = recording(); rec && rec->start) {
        uint32 bytes = 4 * (n + 1);
        if (rec->pos + bytes > rec->end) {
            record_overflow(rec, bytes);
            return;
        }
        uint32* w = (uint32*)mem::ptr(rec->pos);
        w[0] = op | (n << 8);
        memcpy(w + 1, payload, n * 4);
        rec->pos += bytes;
#ifdef WWHD_DECOMP_FAST
        if (cheapib::on()) cheapib::note_recorded(bytes);
#endif
        return;
    }
    if (g_render_thread) {
        enqueue(op, payload, n);
        return;
    }
    std::lock_guard<std::recursive_mutex> lk(g_exec_mutex);
    host::with_autorelease_pool([&] { execute_one(op, payload, n); });
}

// host-only commands never go into display lists
static void emit_host(Op op, std::initializer_list<uint32> payload) {
    if (g_render_thread) {
        enqueue(op, payload.begin(), (uint32)payload.size());
        return;
    }
    std::lock_guard<std::recursive_mutex> lk(g_exec_mutex);
    host::with_autorelease_pool([&] { execute_one(op, payload.begin(), (uint32)payload.size()); });
}
#ifdef WWHD_DECOMP_FAST
// cheapib stage 2 (game thread, top level): a replayed pass's vertex writes, in order with its calls
void cheapib_vtx_emit(void* writes) {
    emit_host(OP_CHEAPIB_VTX, {uint32(uintptr_t(writes)), uint32(uint64_t(uintptr_t(writes)) >> 32)});
}
#endif

// 60 fps (generated, framegen.h): the camera of the frame being drawn, host-only (also while a display
// list is being recorded: the camera belongs to the frame, not to the list). Never called while off.
void framegen_camera(const uint32* words, uint32 n) {
    if (g_render_thread) {
        enqueue(OP_FRAMEGEN_CAMERA, words, n);
        return;
    }
    std::lock_guard<std::recursive_mutex> lk(g_exec_mutex);
    host::with_autorelease_pool([&] { execute_one(OP_FRAMEGEN_CAMERA, words, n); });
}

#ifdef WWHD_HAS_VULKAN
static gfxvk::BackgroundCheckpoint& background_cache_checkpoint() {
    static gfxvk::BackgroundCheckpoint worker([] {
        host::set_thread_name("Vulkan cache save");
        // If a periodic write was already in flight, wait outside execution
        // and take a second snapshot for any newer revision before returning.
        for (int pass = 0; pass < 2; ++pass) {
            std::function<void()> wait;
            {
                std::lock_guard<std::recursive_mutex> lk(g_exec_mutex);
                host::with_autorelease_pool([&] { wait = gfxvk::background_renderer_caches(); });
            }
            if (wait) wait();
        }
    });
    return worker;
}
void request_background_vulkan_cache_checkpoint() {
    // SDL can send lifecycle events while main-thread Vulkan initialization is still running.
    // Do not create the saver or inspect renderer/cache objects until publication completes.
    if (!gfxvk::background_renderer_caches_ready()) return;
    background_cache_checkpoint().request();
}
#ifdef __ANDROID__
void quiesce_quest_presentation() {
    if (!gfxvk::background_renderer_caches_ready()) return;
    std::lock_guard<std::recursive_mutex> lk(g_exec_mutex);
    gfxvk::wait_idle();
}
#endif
void checkpoint_present_observer() {
    if (!present_observer::enabled() || render_gate::closed()) return;
    render_sync();
    std::lock_guard<std::recursive_mutex> lk(g_exec_mutex);
    host::with_autorelease_pool([] { gfxvk::flush_present_observer(); });
}
void checkpoint_vulkan_caches() {
    if (render_gate::closed()) return;
    render_sync();
    std::lock_guard<std::recursive_mutex> lk(g_exec_mutex);
    host::with_autorelease_pool([] { gfxvk::save_renderer_caches(); });
}
void shutdown_vulkan_caches() {
    // The background saver may be waiting for g_exec_mutex. Join before locking.
    gfxvk::disable_background_renderer_caches();
    background_cache_checkpoint().stop();
    render_sync();
    {
        std::lock_guard<std::recursive_mutex> lk(g_exec_mutex);
        // from here the render thread runs only fences and presents nothing: the game goes on sending frames until the
        // process ends (Android: the activity closes it seconds later), and the caches below are gone (issue #849)
        render_gate::close();
        host::with_autorelease_pool([] { gfxvk::shutdown_renderer_caches(); });
    }
    // tests: the game runs on for this long after the shutdown, sending frames, as on Android while the activity
    // closes (every quit path comes here: Quit Game, the file select's Quit, closing the window, Cmd+Q)
    if (const char* linger = getenv("WWHD_QUIT_LINGER_MS")) std::this_thread::sleep_for(std::chrono::milliseconds(std::strtoul(linger, nullptr, 10)));
}
#endif

void set_regs(uint32 first, const uint32* values, uint32 count) {
    if (!count) return;
#ifdef WWHD_NATIVE_DRAW
    // a J3D description being defined (native_j3d_desc.h): register writes are captured as emit's commands are
    if (native_draw::j3ddesc::t_capturing && native_draw::j3ddesc::capture_regs(first, values, count)) return;
#endif
    // the command is the first register and the values: written in place (no staging copy)
    const uint32 n = count + 1;
    if (Recording* rec = recording(); rec && rec->start) {
        const uint32 bytes = 4 * (n + 1);
        if (rec->pos + bytes > rec->end) {
            record_overflow(rec, bytes);
            return;
        }
        uint32* w = (uint32*)mem::ptr(rec->pos);
        w[0] = OP_SET_REGS | (n << 8);
        w[1] = first;
        memcpy(w + 2, values, count * 4);
        rec->pos += bytes;
        return;
    }
    if (g_render_thread) {
        enqueue_regs(first, values, count);
        return;
    }
    std::vector<uint32> buf(n);  // WWHD_NO_RENDER_THREAD (debug)
    buf[0] = first;
    memcpy(&buf[1], values, count * 4);
    emit(OP_SET_REGS, buf.data(), n);
}
void set_reg(uint32 reg, uint32 value) { emit(OP_SET_REGS, {reg, value}); }

void execute(const uint32* words, uint32 count) {
    uint32 i = 0;
    while (i < count) {
        uint32 hdr = words[i];
        Op op = (Op)(hdr & 0xFF);
        uint32 n = hdr >> 8;
#ifdef WWHD_NATIVE_DRAW
        if ((op >= OP_COUNT && op != OP_PACKET_DEFINE && op != OP_PACKET_DRAW && op != OP_J3D_SHAPE &&
             (op < OP_PASS_BEGIN || op > OP_PASS_VIEWPORT) && op != OP_J3D_DESC_DRAW
#ifdef WWHD_DECOMP_FAST
             && op != OP_CHEAPIB_VTX
#endif
             ) ||
            i + 1 + n > count) {
#else
        if (op >= OP_COUNT || i + 1 + n > count) {
#endif
            LOG("[gx2] corrupt display list command %08X", hdr);
            return;
        }
        execute_one(op, &words[i + 1], n);
        i += 1 + n;
    }
}

static void set_context(uint32 ctx) {
#ifdef WWHD_DECOMP_FAST
    CHEAPIB_B1_CONTEXT(ctx)  // (cheapib b1: a replay makes the call's last context active again)
#endif
    sync_shadow();
    if (!ctx) {
        g_shadow = nullptr;
        g_shadow_lazy = false;
        return;
    }
    auto it = g_contexts.find(ctx);
    if (it == g_contexts.end()) {
        g_shadow = nullptr;
        g_shadow_lazy = false;
        return;
    }
    g_shadow = it->second.data();
#ifdef WWHD_DECOMP_FAST
    CHEAPIB_B1_ALU_WRITTEN(mmSQ_ALU_CONSTANT0_0, 0x1000)  // (cheapib b1: a context load may restore any of them)
#endif
    // Draw writes primitive type without updating the context shadow.
    g_register_blocks.touch(uint32(REGADDR::VGT_PRIMITIVE_TYPE), 1);
    ensure_reg_tables();
    if (g_register_blocks.restore(g_regs, g_shadow, [](uint32 reg, uint32 old, uint32 value) {
        return !(g_reg_class[reg] & kRcShaderIrrelevant) && g_key_bits.changed(reg, old, value);
    }, [](uint32 first, const uint32* values, uint32 count) {
        forward::note(first, values, count);
#ifdef WWHD_DECOMP_FAST
        CHEAPIB_B1_ALU_WRITTEN(first, count)  // (cheapib b1: and the other registers of the blocks it changed)
#endif
    })) ++g_shader_state_gen;
    g_shadow_prim = g_shadow[uint32(REGADDR::VGT_PRIMITIVE_TYPE)];
    g_shadow_lazy = true;
    bump_all_vk_stage_gens();
    note_full_state_change();
    rprof::g_reg_dirty |= 2;  // draw classifier: a context load counts as a full state change
}

constexpr uint32 kColorBufferWords = 0x9C / 4, kDepthBufferWords = 0xAC / 4, kSurfaceWords = 0x74 / 4;
// struct copies carried in a command, placed back in guest memory for the renderer (commands run
// one at a time, so a couple of fixed slots suffice)
static uint32 unpack_struct(const uint32* words, uint32 count, int slot) {
    static uint32 scratch = 0;
    if (!scratch) scratch = mem::host_alloc(2 * 0x100, 0x40);
    uint32 addr = scratch + slot * 0x100;
    memcpy(mem::ptr(addr), words, count * 4);
    return addr;
}

// Vulkan: GX2DrawDone queues the work instead of waiting for an idle device (the default on every
// platform since 2026-10-07; WWHD_VK_LAZY_DRAW_DONE=0 restores the full wait). The Metal renderer
// reads large vertex buffers straight from guest memory, so it keeps the real GPU wait.
static bool lazy_draw_done() {
    static const bool on = [] {
        const char* e = getenv("WWHD_VK_LAZY_DRAW_DONE");
        return render::vulkan() && (!e || atoi(e) != 0);
    }();
    return on;
}

static bool g_drc_saw_layout = false;
static void execute_op(Op op, const uint32* p, uint32 n);
// every op is counted and (sampled) timed for the render-thread profiler (render_prof.h); display-list
// calls are not timed themselves: their ops are
static void execute_one(Op op, const uint32* p, uint32 n) {
    if (!render_gate::runs(op == OP_FENCE)) [[unlikely]] return;  // the renderer is shut down (quitting: render_gate.h)
#ifdef WWHD_DECOMP_FAST
    if (drawoff::g_census) drawoff::g_tag = op;  // (the census notes which command read a range)
#endif
    rprof::Op kind;
    if (draw_runs::any_on() && draw_runs::before_op(op, p, n)) return;  // (draw_runs.h)
    if (run_census::on()) [[unlikely]] {  // (diagnostics: draw_run_census.h)
        if (op == OP_SET_REGS) { if (n && p[0] < kNumRegs && n - 1 <= kNumRegs - p[0]) run_census::regs(g_regs, p[0], p + 1, n - 1); }
        else if (op == OP_DRAW || op == OP_DRAW_INDEXED) run_census::draw(g_regs, op, p, n, op == OP_DRAW_INDEXED);
        else if (op == OP_SWAP) { run_census::other_op(false); run_census::frame_end(); }
#ifdef WWHD_NATIVE_DRAW
        else if (op == OP_PACKET_DRAW) run_census::other_op(true);
#endif
        else if (op != OP_NOP && op != OP_DEBUG_CONTEXT && op != OP_SUBMITTED_UNIFORMS && op != OP_CALL) run_census::other_op(false);
    }
#ifdef WWHD_NATIVE_DRAW
    // J3D described draws (native_j3d_desc_draw.h, mode 2): a command that may read or write registers ends the run
    // (its register effects settled first)
    if (op != OP_J3D_DESC_DRAW && op != OP_NOP && op != OP_DEBUG_CONTEXT && op != OP_SUBMITTED_UNIFORMS &&
        op != OP_INVALIDATE)
        native_draw::j3ddesc::d1::foreign();
    // a collected multi-draw or shader-rewrite batch is drawn before any other command but register writes and packet
    // definitions (define: when it changes the packet; register writes: the next instance's replayable check) and pass
    // descriptions (they record nothing: native_pass.h)
    if (op != OP_PACKET_DRAW && op != OP_PACKET_DEFINE && op != OP_SET_REGS && op != OP_NOP &&
        (op < OP_PASS_BEGIN || op > OP_PASS_VIEWPORT) &&
        (op != OP_J3D_DESC_DRAW || native_draw::j3ddesc::mode() != 1)) {  // (mode 1: a description, records nothing)
        if (native_draw::g_mdiPending) native_draw::flush_mdi();
        if (native_draw::g_batchPending) native_draw::flush_batch();
        // WWHD_VK_BATCH_AT_PASS_END: a deferred draw-batch submission, once no pass is open (never before the swap's)
        if (native_draw::g_batchSubmitPending) {
            if (op == OP_SWAP) native_draw::g_batchSubmitPending = false;
            else native_draw::batch_submit_point();
        }
    }
    // native_pass.h: every draw checked against the open pass description
    if ((op == OP_DRAW || op == OP_DRAW_INDEXED || (op == OP_PACKET_DRAW && n >= 2 && p[1] != native_draw::kNoDraw)) &&
        native_pass::on())
        native_pass::note_draw(g_regs);
    // shadow-slice instancing (native_draw/j3d_desc_depth_inst.h): collected depth draws are drawn before a command
    // that may touch or read their cascade
    if (native_draw::j3ddesc::depth::g_instPending) native_draw::j3ddesc::depth::inst_before_op(op, p, n, g_regs);
#endif
    switch (op) {
    case OP_DEBUG_CONTEXT: g_draw_context.store(n ? p[0] : 0, std::memory_order_relaxed); return;
    case OP_SUBMITTED_UNIFORMS:
#ifdef WWHD_DECOMP_FAST
        // drawoff c2 (drawoff/drawoff.h): words 2-3 the call's vertex copies; 5 words: a bind's copy outside lists
        if (n == 5) { drawoff::render_vertex_overlay((void*)(uintptr_t(p[2]) | (uint64_t(p[3]) << 32))); return; }
        if (drawoff::g_vertex_on || drawoff::g_census) drawoff::render_vertex_snapshot(n >= 4 ? (void*)(uintptr_t(p[2]) | (uint64_t(p[3]) << 32)) : nullptr);
#endif
#ifdef WWHD_NATIVE_DRAW
        ++native_draw::g_epoch;
#endif
        set_active_snapshot(n >= 2 ? (submitted::Snapshot*)(uintptr_t(p[0]) | (uint64_t(p[1]) << 32)) : nullptr);
        return;
#ifdef WWHD_DECOMP_FAST
    case OP_CHEAPIB_VTX:
        if (n >= 2) cheapib::vtx_apply((void*)(uintptr_t(p[0]) | (uint64_t(p[1]) << 32)));
        return;
#endif
    case OP_CALL: execute_op(op, p, n); return;
    case OP_SET_REGS: case OP_SET_PROJ_REGS: kind = rprof::kOpRegs; break;
    case OP_DRAW: case OP_DRAW_INDEXED: kind = rprof::kOpDraw; rprof::classify_draw(); break;
#ifdef WWHD_NATIVE_DRAW
    case OP_PACKET_DRAW: kind = rprof::kOpDraw; rprof::classify_draw(); break;
    // a described J3D draw is a draw (D1: native_j3d_desc_draw.h); the other modes only describe it, the draw follows
    case OP_J3D_DESC_DRAW:
        if (native_draw::j3ddesc::d1::on()) { kind = rprof::kOpDraw; rprof::classify_draw(); }
        else kind = rprof::kOpOther;
        break;
#endif
    case OP_CLEAR_COLOR: case OP_CLEAR_DEPTH: case OP_CLEAR_BUFFERS: kind = rprof::kOpClear; break;
    case OP_COPY_SURFACE: kind = rprof::kOpCopy; break;
    case OP_COPY_TO_SCAN: kind = rprof::kOpScan; break;
    case OP_INVALIDATE: kind = rprof::kOpInvalidate; break;
    case OP_PEEK_Z: kind = rprof::kOpCopy; break;
    case OP_FLUSH: kind = rprof::kOpFlush; break;
    case OP_DRAW_DONE: kind = rprof::kOpDrawDone; break;
    case OP_SWAP: kind = rprof::kOpSwap; break;
    default: kind = rprof::kOpOther; break;
    }
    // even frame delivery: a held frame is presented when its time has come (checked before each
    // draw, clear and copy, which is fine-grained enough: one takes a few microseconds)
    if (kind != rprof::kOpOther && kind != rprof::kOpRegs) {
        const int64_t due = render::present_due();
        if (due && (due_ticks::enabled() ? due_ticks::reached(due, steady_ns) : steady_ns() >= due)) render::service_present();
        if (due && due_ticks::enabled() && (due_ticks::g_converted == 1 || due_ticks::g_converted == 1000)) {
            LOG("[gx2] WWHD_PRESENT_DUE_TICKS=1: held-frame due checks on the CPU counter (%llu held frames)",
                (unsigned long long)due_ticks::g_converted);
            ++due_ticks::g_converted;  // (logged once per mark: 1 -> 2, 1000 -> 1001)
        }
    }
    rprof::g_op_code = op;
#ifdef WWHD_NATIVE_DRAW
    rprof::g_draw_kind = op == OP_J3D_DESC_DRAW ? rprof::kDrawKindJ3dDesc
                         : op != OP_PACKET_DRAW ? rprof::kDrawKindTranslated
                         : n >= 2 && p[1] != native_draw::kNoDraw ? rprof::kDrawKindPacket : rprof::kDrawKindPacketNoDraw;
    if (rprof::g_draw_kind == rprof::kDrawKindPacket && rprof::enabled()) {
        const native_draw::Packet* pk = native_draw::packet(p[0]);
        rprof::g_draw_site = pk ? pk->site : 0;
    }
#endif
    const uint64_t started = rprof::op_begin(kind);
    execute_op(op, p, n);
    rprof::op_end(kind, started);
    if (op == OP_SWAP) {
        rprof::frame_end(n >= 2 && p[1]);  // applies a change of the profiling setting
        g_classify = rprof::enabled();
    }
}

// Test only: WWHD_TEST_RENDER_LOAD_MS=x / WWHD_TEST_GAME_LOAD_MS=x busy-wait x ms per frame on the
// render thread (before each swap is executed) / on the game thread (at each GX2SwapScanBuffers):
// the frame time of a slower computer, for measuring frame pacing (docs/performance.md).
// WWHD_TEST_GAME_LOAD_MS=x:y busy-waits x ms at the swap of a logic step's frame and y ms at an
// in-between frame's (the uneven passes of a phone whose game thread is the bottleneck).
// WWHD_TEST_RENDER_LOAD_MS=x:y likewise on the render thread (a logic frame's and an in-between frame's swap).
static void test_frame_load(const char* name, bool hold = false) {
    const char* e = getenv(name);
    const char* colon = e ? strchr(e, ':') : nullptr;
    const double ms = e ? (hold && colon ? atof(colon + 1) : atof(e)) : 0;
    if (ms <= 0) return;
    const auto until = std::chrono::steady_clock::now() + std::chrono::nanoseconds(int64_t(ms * 1e6));
    while (std::chrono::steady_clock::now() < until) {}
}

static void execute_op(Op op, const uint32* p, uint32 n) {
#ifdef WWHD_NATIVE_DRAW
    // a packet's lowered state holds while only register writes that change nothing and its own instances come
    // (native_draw.h); any other command may change what the full draw would resolve (a packet definition: when it
    // changes the packet, native_draw::define; pass descriptions: native_pass.h, no state; a layout projection: its
    // register writes decide, as OP_SET_REGS: native_draw::projection_as_regs)
    // (J3D descriptions: no state, native_j3d_desc.h)
    if (op != OP_NOP && op != OP_SET_REGS && op != OP_CALL && op != OP_PACKET_DRAW && op != OP_PACKET_DEFINE &&
        (op < OP_PASS_BEGIN || op > OP_PASS_VIEWPORT) && (op != OP_SET_PROJ_REGS || !native_draw::projection_as_regs()) &&
        op != OP_J3D_DESC_DRAW)
        ++native_draw::g_epoch;
    // a J3D draw's name holds for the draw right after it (register writes may come in between)
    if (op != OP_NOP && op != OP_SET_REGS && op != OP_DRAW_INDEXED && op != OP_J3D_SHAPE && op != OP_J3D_DESC_DRAW)
        native_draw::g_j3dKey = 0;
    if (native_draw::j3ddesc::g_trace && op != OP_SET_REGS && op != OP_NOP) native_draw::j3ddesc::trace_op(op, p, n);
    // a J3D description waiting for the site's draw (verify): any other command in between is counted
    // (an invalidate writes no register: the site's shader-mode bind makes one)
    if (native_draw::j3ddesc::g_pending && op != OP_NOP && op != OP_SET_REGS && op != OP_CALL && op != OP_DRAW_INDEXED &&
        op != OP_J3D_SHAPE && op != OP_INVALIDATE)
        native_draw::j3ddesc::command(op);
#endif
    switch (op) {
    case OP_NOP: break;
    case OP_SET_REGS:
#ifdef WWHD_NATIVE_DRAW
        if (native_draw::j3ddesc::g_trace) native_draw::j3ddesc::trace_write(p[0], n - 1);  // (debug)
#endif
        apply_regs(p[0], p + 1, n - 1);
        break;
    case OP_DRAW:
        if (forward::g_check) [[unlikely]] forward_check_draw();
        render::draw(g_regs, p[0], p[1], 0, 0, p[2], p[3]);
        if (forward::g_check) [[unlikely]] forward_check_drawn();
        break;
    case OP_DRAW_INDEXED:
        if (forward::g_check) [[unlikely]] forward_check_draw();
#ifdef WWHD_NATIVE_DRAW
        if (native_draw::j3ddesc::g_pending) native_draw::j3ddesc::site_draw(g_regs, p, n);  // (verify)
#endif
        render::draw(g_regs, p[0], p[1], p[2], p[3], p[4], p[5]);
        if (forward::g_check) [[unlikely]] forward_check_drawn();
#ifdef WWHD_NATIVE_DRAW
        native_draw::g_j3dKey = 0;  // (taken by the Vulkan draw; any other renderer leaves it)
#endif
        break;
    case OP_CLEAR_COLOR: {
        const uint32* q = p + kColorBufferWords;
        float rgba[4] = {bitsf(q[0]), bitsf(q[1]), bitsf(q[2]), bitsf(q[3])};
        render::clear_color(g_regs, unpack_struct(p, kColorBufferWords, 0), rgba);
        break;
    }
    case OP_CLEAR_DEPTH: {
        const uint32* q = p + kDepthBufferWords;
        render::clear_depth_stencil(g_regs, unpack_struct(p, kDepthBufferWords, 0), bitsf(q[0]), q[1], q[2]);
        break;
    }
    case OP_CLEAR_BUFFERS: {
        uint32 cb = unpack_struct(p, kColorBufferWords, 0), db = unpack_struct(p + kColorBufferWords, kDepthBufferWords, 1);
        const uint32* q = p + kColorBufferWords + kDepthBufferWords;
        float rgba[4] = {bitsf(q[0]), bitsf(q[1]), bitsf(q[2]), bitsf(q[3])};
        render::clear_color(g_regs, cb, rgba);
        render::clear_depth_stencil(g_regs, db, bitsf(q[4]), q[5], q[6]);
        break;
    }
    case OP_COPY_SURFACE: {
        // debug: WWHD_GX2_DELAY_COPY=ms stalls the render thread before each surface copy (a slow
        // or busy render thread; reproduced the agl boot crash every time before GX2CopySurface waited)
        static const int delay = getenv("WWHD_GX2_DELAY_COPY") ? atoi(getenv("WWHD_GX2_DELAY_COPY")) : 0;
        if (delay) std::this_thread::sleep_for(std::chrono::milliseconds(delay));
        uint32 src = unpack_struct(p, kSurfaceWords, 0);
        const uint32* q = p + kSurfaceWords;
        uint32 dst = unpack_struct(q + 2, kSurfaceWords, 1);
        const uint32* r = q + 2 + kSurfaceWords;
        render::copy_surface(src, q[0], q[1], dst, r[0], r[1]);
        break;
    }
    case OP_COPY_TO_SCAN: render::copy_to_scan(unpack_struct(p, kColorBufferWords, 0), p[kColorBufferWords]); break;
#ifdef WWHD_DECOMP_FAST
    case OP_CALL: {
        static thread_local int depth = 0;  // (drawoff: top-level calls in its trace, every list in its census)
        // cheapib b1 (cheapib_b1.h): a top-level call of a replayed in-between re-emits the logic pass's commands
        if (depth == 0 && cheapib::b1_call_begin(p[0], p[1])) break;
        if (drawoff::g_census || drawoff::g_trace) drawoff::render_call(p[0], p[1], true, depth);
        depth++;
        // c2 (drawoff/drawoff.h): the list's body as it was when its top-level call was made
        const uint8_t* body = drawoff::g_vertex_on ? drawoff::vertex_bytes(p[0], p[1]) : nullptr;
        execute(body ? (const uint32*)body : (const uint32*)mem::ptr(p[0]), p[1] / 4);
        depth--;
        if (drawoff::g_trace) drawoff::render_call(p[0], p[1], false, depth);
        if (depth == 0) cheapib::b1_call_end();
        break;
    }
#else
    case OP_CALL: execute((const uint32*)mem::ptr(p[0]), p[1] / 4); break;
#endif
    case OP_SET_CONTEXT: set_context(p[0]); break;
    case OP_INVALIDATE: render::invalidate(p[0], p[1], p[2]); break;
    case OP_EXPAND_COLOR: case OP_EXPAND_DEPTH: break;  // MSAA/HiZ decompression: nothing to do on the host
    case OP_PEEK_Z: render::peek_z(p, n); break;  // answered (gfx::depth_peek) when its copy completes
    case OP_FLUSH: render::guest_flush(); break;  // Vulkan: asynchronous submission
    case OP_DRAW_DONE:
        // The Vulkan renderer writes GPU results back to guest memory only for linear surfaces (guest data is copied
        // into fenced upload slices when work is recorded), so GX2DrawDone needs this op executed
        // (render_sync in the HLE), not an idle GPU. Lazy DrawDone (lazy_draw_done(), the default)
        // queues the work instead of waiting for the whole device every frame. A payload word of 1
        // (save states) always waits for the idle GPU (a platform backend's gpu_idle, else wait_idle),
        // then the CPU reads back linear render targets (backend_hooks.h).
        draw_done(lazy_draw_done(), n && p[0]);
        break;
    case OP_SWAP: {
        static const bool load = getenv("WWHD_TEST_RENDER_LOAD_MS") != nullptr;
        if (load) test_frame_load("WWHD_TEST_RENDER_LOAD_MS", n >= 2 && p[1]);  // (x:y: y ms for an in-between frame)
        if (n) render::set_frame_aspect(gx2::bitsf(p[0]));  // aspect ratio from the next frame on (aspect.cpp)
        if (n >= 3 && p[2]) render::request_capture();
        if (n >= 5 && present_observer::enabled())
            present_observer::render_swap(uint64_t(p[3]) | (uint64_t(p[4]) << 32), render::frame_count());
        render::set_present_interval(n >= 6 ? p[5] : 0u, n >= 2 && p[1]);
        if (latency_test::on()) {  // (test: latency_test.h; OP_SWAPs execute in the game's swap order)
            static uint64_t swaps = 0;
            latency_test::render_swap(++swaps, render::frame_count());
        }
        gfx::capture_schedule::g_pass_dump = n >= 7 ? p[6] : 0u;  // (WWHD_DUMP_PASS)
        tall_gamepad::set_drc_has_layout(g_drc_saw_layout);
        g_drc_saw_layout = false;
        render::swap();
#ifdef WWHD_DECOMP_FAST
        if (drawoff::flip_time()) ::note_frames_done();
#endif
        if (latency_test::on()) {
            static uint64_t swapped = 0;
            latency_test::render_swapped(++swapped);
        }
#ifdef WWHD_DECOMP_FAST
        if (drawoff::g_census || drawoff::g_trace || drawoff::g_vertex_on) drawoff::render_swap();  // (the render frame's end)
#endif
#ifdef WWHD_NATIVE_DRAW
        native_draw::frame_end();
        if (native_pass::on()) native_pass::frame_end();
        native_draw::j3ddesc::d1::frame_end();
#endif
        break;
    }
    case OP_SET_PROJ_REGS: {
        uint32 v[16];
        memcpy(v, p + 1, sizeof v);
        float kx, ky;
        if (n == 17 && render::target_aspect_factors(g_regs[mmCB_COLOR0_TILE] & 0xFFFF, g_regs[mmCB_COLOR0_FRAG], kx, ky))
            for (int i = 0; i < 4; i++) {  // rows x and y: the 16:9 layout space centred in the wider picture
                v[i] = fbits(bitsf(v[i]) / kx);
                v[4 + i] = fbits(bitsf(v[4 + i]) / ky);
            }
        // Tall GamePad mode: DRC target on a ~31:27 window → expand the layout canvas vertically
        // so the render target can be stretched to fill the window without distortion.
        else if (n == 17 && tall_gamepad::active() &&
                 tall_gamepad::is_drc_target(g_regs[mmCB_COLOR0_TILE] & 0xFFFF, g_regs[mmCB_COLOR0_FRAG])) {
            g_drc_saw_layout = true;
            const float drc_ky = tall_gamepad::drc_ky();
            for (int i = 0; i < 4; i++)
                v[4 + i] = fbits(bitsf(v[4 + i]) / drc_ky);
        }
        apply_regs(p[0], v, std::min<uint32>(n - 1, 16));
        if (n == 17) stereo::tag_layout(p[0], v);
        break;
    }
    case OP_LAYOUT_CONTENT:
        aspect::set_content_clip(n && p[0]);
        if (n >= 2) stereo::layout_draw(p[1] != 0);
        // A photo pane samples the canonical captured image. Changing that
        // policy invalidates continued texture bindings, even with identical registers.
        if (const bool photo = n >= 3 && p[2]; photo != stereo::layoutPhotograph) {
            stereo::layoutPhotograph = photo;
            note_full_state_change();
        }
        break;
#if WWHD_ONLINE
    case OP_SEE_THROUGH:
        see_through(n ? p[0] : 0);
        break;
#endif
    case OP_CLOUDS_BEGIN:
        cloud_proto::g_active_seq = n ? p[0] : 0;
        cloud_proto::g_drawn = false;
        if (render::g_backend->sky_clouds_begin && cloud_proto::g_active_seq)
            render::g_backend->sky_clouds_begin(g_regs, cloud_proto::g_active_seq);
        break;
    case OP_CLOUDS_END:
        if (cloud_proto::g_on_end && cloud_proto::g_active_seq) cloud_proto::g_on_end();
        cloud_proto::g_active_seq = 0;
        break;
    case OP_GAMEPAD_BACKDROP:
        if (render::g_backend->gamepad_backdrop_scope)
            render::g_backend->gamepad_backdrop_scope(g_regs, n && p[0]);
        break;
    case OP_LAYOUT_ROOT: {
        uint32_t w = g_regs[mmCB_COLOR0_TILE] & 0xFFFF, h = g_regs[mmCB_COLOR0_FRAG];
        float kx, ky;
        // Tall GamePad mode: classify TV and GamePad targets explicitly, so a root drawn to both screens keeps
        // its TV matrices for its TV draw even while the TV aspect is 16:9 (target_aspect_factors is
        // false for every target then).
        bool tv = tall_gamepad::active() ? tall_gamepad::is_tv_target(w, h)
                                         : render::target_aspect_factors(w, h, kx, ky);
        bool drc = tall_gamepad::active() && tall_gamepad::is_drc_target(w, h);
        aspect::layout_root_target(p[0], n >= 2 ? p[1] : 0u, tv, drc);
        break;
    }
    // 60 fps (generated, framegen.h): only emitted while it is on
    case OP_FRAMEGEN_CAMERA:
        if (render::g_backend->framegen_camera) render::g_backend->framegen_camera(p, n);
        break;
    case OP_HUD_LAYOUT:  // (60 fps (generated), FXAA before the HUD: hud_layout.h)
        if (render::g_backend->hud_layout)
            render::g_backend->hud_layout(g_regs[mmCB_COLOR0_BASE], g_regs[mmCB_COLOR0_TILE] & 0xFFFF, g_regs[mmCB_COLOR0_FRAG],
                                               g_regs[mmDB_DEPTH_BASE]);
        break;
#ifdef WWHD_NATIVE_DRAW
    case OP_PACKET_DEFINE: native_draw::define(p, n); break;
    case OP_PASS_BEGIN: native_pass::begin(p, n); break;
    case OP_PASS_LOAD: native_pass::load(p, n); break;
    case OP_PASS_END: native_pass::end(p, n); break;
    case OP_PASS_COPY: native_pass::copy(p, n); break;
    case OP_PASS_VIEWPORT: native_pass::viewport(p, n); break;
    case OP_J3D_SHAPE: native_draw::j3d_shape(p, n); break;
    case OP_J3D_DESC_DRAW:  // (mode 2: the draw, native_j3d_desc_draw.h; else D0's describe and verify)
        if (native_draw::j3ddesc::d1::on()) native_draw::j3ddesc::d1::draw(g_regs, apply_regs, p, n);
        else native_draw::j3ddesc::draw(g_regs, p, n);
        break;
    case OP_PACKET_DRAW: {
        // the instance's register effects, exactly as the site's skipped calls make them, in the site's order:
        // GX2Set{Pixel,Vertex,Geometry}UniformBlock (gx2_resources.cpp uniform_block), GX2SetFetchShader and
        // GX2SetAttribBuffer per buffer; they belong to the instance, so they keep the packet's state valid
        using namespace native_draw;
        const Packet* pk = n >= kDrawHead ? packet(p[0]) : nullptr;
        if (!pk) break;
#ifdef WWHD_DECOMP_FAST
        if (drawoff::g_census) drawoff::g_tag = OP_PACKET_DRAW | (pk->site << 8);
#endif
        const uint32 kind = p[1], blocks = p[2] & 0xFF, hasVertex = (p[2] >> 8) & 1, noFetch = (p[2] >> 9) & 1,
                     buffers = (p[2] >> 12) & 0xF, hasRange = (p[2] >> 16) & 1, regRanges = (p[2] >> 20) & 0xF;
        const uint32 fixedWords = kDrawHead + blocks * kBlockWords +
                                  (hasVertex ? (noFetch ? 0 : kVertexHead) + buffers * kBufferWords : 0) +
                                  (hasRange ? kRangeWords : 0);
        uint32 regEnd = fixedWords;  // the register ranges: each {key, count, values}
        for (uint32 i = 0; i < regRanges && regEnd + kRegHead <= n; ++i) regEnd += kRegHead + p[regEnd + 1];
        if (blocks > kMaxBlocks || buffers > kMaxBuffers || regRanges > kMaxRegRanges || n != regEnd ||
            (kind != kNoDraw && kind >= pk->meshCount))
            break;
        const uint64_t epoch = g_epoch, bumps = g_journalBumps;
        static const uint32 stageBase[3] = {mmSQ_VTX_UNIFORM_BLOCK_START, mmSQ_PS_UNIFORM_BLOCK_START,
                                            mmSQ_GS_UNIFORM_BLOCK_START};
        const uint32* q = p + kDrawHead;
        for (uint32 i = 0; i < blocks; ++i, q += kBlockWords) {
            const uint32 stage = q[0] >> 16, location = q[0] & 0xFFFF;
            const uint32 w[7] = {q[1], q[2] - 1, 0, 1, 0, 0, 0xC0000000};
            if (stage < 3) apply_regs(stageBase[stage] + location * 7, w, 7);
        }
        if (hasVertex) {
            if (!noFetch) {  // (no-fetch: GX2SetAttribBuffer alone)
                apply_regs(mmSQ_PGM_START_FS, q, 1);
                apply_regs(mmSQ_PGM_START_FS + 1, q + 1, 1);
                q += kVertexHead;
            }
            for (uint32 i = 0; i < buffers; ++i, q += kBufferWords) {
                const uint32 w[7] = {q[1], q[2] - 1, (q[3] & 0xFFFF) << 11, 0, 0, 0, 0xC0000000};
                apply_regs(mmSQ_VTX_ATTRIBUTE_BLOCK_START + q[0] * 7, w, 7);
            }
        }
        if (hasRange) q += kRangeWords;
        // GX2Set{Vertex,Pixel}UniformReg (gx2_resources.cpp uniform_regs: the ALU constants, + 0x400 for vertex; the
        // count was made a multiple of 4 and clamped by the site); a range outside the packet's declared ones ends the
        // lowered state like any register write
        bool outside = false;
        for (uint32 i = 0; i < regRanges; ++i) {
            const uint32 stage = q[0] >> 16, offset = q[0] & 0xFFFF, words = q[1];
            if (stage < 2 && offset + words <= 0x400) {
                if (!reg_declared(*pk, stage, offset, words)) outside = true;
                apply_regs(mmSQ_ALU_CONSTANT0_0 + reg_first(q[0]), q + kRegHead, words);
            }
            q += kRegHead + words;
        }
        if (outside) count(pk->site, kRegOutside);
        else {
            g_epoch = epoch;
            g_journalBumps = bumps;  // (their writes stay in the journal)
        }
        q = p + fixedWords - (hasRange ? kRangeWords : 0);
        Mesh range;
        if (hasRange && kind != kNoDraw) range = {pk->mesh[kind].prim, q[0], pk->mesh[kind].indexType, q[1]};
        if (kind != kNoDraw) draw(g_regs, *pk, kind, hasRange ? &range : nullptr);
        break;
    }
#endif
    case OP_SETUP_CONTEXT:
        sync_shadow();
        g_contexts[p[0]].assign(kNumRegs, 0);
        g_shadow = g_contexts[p[0]].data();
        g_shadow_lazy = false;
        g_shadow_prim = 0;
        break;
    case OP_FENCE: {
        std::lock_guard<std::mutex> lk(g_q_mutex);
        g_fence_done = std::max<uint64_t>(g_fence_done, p[0]);
        g_q_done_cv.notify_all();
#ifdef WWHD_DECOMP_FAST
        if (drawoff::g_trace) drawoff::render_fence(p[0]);
#endif
        break;
    }
    default: break;
    }
}

// ---------------------------------------------------------------- default state
static void set_default_state() {
    // GX2SetShaderModeEx(UNIFORM_REGISTER, ...)
    LATTE_SQ_CONFIG sq;
    sq.set_DX9_CONSTS(true).set_ALU_INST_PREFER_VECTOR(true).set_PS_PRIO(3).set_VS_PRIO(2).set_GS_PRIO(1).set_ES_PRIO(0);
    set_reg(REGADDR::SQ_CONFIG, sq.getRawValue());
    set_reg(REGADDR::VGT_GS_MODE, 0);
    LATTE_PA_CL_VTE_CNTL vte{};
    vte.set_VPORT_X_OFFSET_ENA(true).set_VPORT_X_SCALE_ENA(true).set_VPORT_Y_OFFSET_ENA(true).set_VPORT_Y_SCALE_ENA(true);
    vte.set_VPORT_Z_OFFSET_ENA(true).set_VPORT_Z_SCALE_ENA(true).set_VTX_W0_FMT(true);
    set_reg(REGADDR::PA_CL_VTE_CNTL, vte.getRawValue());
    set_reg(REGADDR::DB_DEPTH_CONTROL, (1 << 1) | (1 << 2) | (1 << 4));  // z test + write, LESS
    LATTE_SX_ALPHA_TEST_CONTROL at;
    at.set_ALPHA_FUNC(LATTE_SX_ALPHA_TEST_CONTROL::E_ALPHA_FUNC::LESS).set_ALPHA_TEST_ENABLE(false);
    set_reg(REGADDR::SX_ALPHA_TEST_CONTROL, at.getRawValue());
    set_reg(REGADDR::SX_ALPHA_REF, 0);
    LATTE_PA_SU_SC_MODE_CNTL pm{};
    pm.set_FRONT_FACE(LATTE_PA_SU_SC_MODE_CNTL::E_FRONTFACE::CCW);
    pm.set_FRONT_POLY_MODE(LATTE_PA_SU_SC_MODE_CNTL::E_PTYPE::TRIANGLES).set_BACK_POLY_MODE(LATTE_PA_SU_SC_MODE_CNTL::E_PTYPE::TRIANGLES);
    set_reg(REGADDR::PA_SU_SC_MODE_CNTL, pm.getRawValue());
    set_reg(REGADDR::VGT_MULTI_PRIM_IB_RESET_INDX, 0xFFFFFFFF);
    set_reg(REGADDR::CB_TARGET_MASK, 0xFFFFFFFF);
    for (int i = 0; i < 4; i++) set_reg(REGADDR::CB_BLEND_RED + i, 0);
    set_reg(REGADDR::PA_SU_POINT_SIZE, LATTE_PA_SU_POINT_SIZE().set_WIDTH(8).set_HEIGHT(8).getRawValue());
    LATTE_CB_COLOR_CONTROL cc;
    cc.set_SPECIAL_OP(LATTE_CB_COLOR_CONTROL::E_SPECIALOP::NORMAL).set_ROP(LATTE_CB_COLOR_CONTROL::E_LOGICOP::COPY);
    set_reg(REGADDR::CB_COLOR_CONTROL, cc.getRawValue());
    LATTE_PA_CL_CLIP_CNTL clip{};
    clip.set_DX_LINEAR_ATTR_CLIP_ENA(true);
    set_reg(REGADDR::PA_CL_CLIP_CNTL, clip.getRawValue());
    set_reg(mmDB_DEPTH_CLEAR, fbits(1.0f));
}

}  // namespace gx2

using namespace gx2;

// ---------------------------------------------------------------- init / timing
// Display timing, modelled on the hardware: vsync ticks at 60 Hz on its own clock, and a requested
// flip executes on the first vsync that is at least `swap interval` vsyncs after the previous flip.
// Games pace themselves by waiting for vsync until their flips have executed.
// 120/240 fps frame interpolation needs 4/8 flips per logic step: the virtual vsync then ticks 2/4
// times per 59.94 Hz vsync, and 40 fps (4 flips per 3 steps) every 1.5 vsyncs. The clock counts
// quarter vsyncs ("ticks"); a vsync at the current rate is a granule of ticks (interp::
// vsync_granule_ticks: 4, 2, 1; 6 at 40 fps), and every vsync count below is in ticks, rounded to
// granules, so at 30/60 fps (granule 4) the timing is the 59.94 Hz one exactly.
static uint64_t g_swap_count = 0, g_flip_count = 0;
#ifdef WWHD_DECOMP_FAST
static bool g_c2_swapped = false;  // drawoff c2: no GX2WaitForVsync since the last swap (game thread)
#endif
namespace gx2 { uint64_t flips_presented() { return __atomic_load_n(&g_flip_count, __ATOMIC_RELAXED); } }  // live fps in the title
static uint32 g_swap_interval = 1;  // as set by the game (frame interpolation halves it)
namespace interp { uint32_t effective_swap_interval(uint32_t game); uint64_t logic_steps(); uint32_t vsync_granule_ticks(); uint64_t step_ticks(uint32_t game); bool paced_step_schedule(); int64_t frame_interval_ns(); int mode(); bool dump_pass_take(int want, uint64_t* step); }
static std::mutex g_flip_mutex;
static const auto g_vsync_epoch = std::chrono::steady_clock::now();
static constexpr std::chrono::nanoseconds kVsyncPeriod(16683333);  // 59.94 Hz
static constexpr uint64_t kTicksPerVsync = 4;
// a flip also waits for the GPU to finish that frame, as on hardware: the game reuses a frame's
// buffers once its flip has executed
// (at: when it was swapped; step: the first frame of a logic step, not an interpolation hold pass)
struct PendingFlip { uint64_t swap; std::chrono::steady_clock::time_point at; bool step; int32_t adjustment; };
static std::deque<PendingFlip> g_pending_flips;
static uint64_t g_last_flip_vsync = 0;  // tick (a granule boundary)
static uint64_t g_last_flip_time = 0;  // timebase
static int64_t g_count_offset = 0;     // guest-visible swap/flip counts minus ours (set by a loaded save state)

// The clock is advanced (g_vsync_shift) when a late flip moves the grid (vsync_pacing.h).
static constexpr vsync_pacing::Clock kVsyncClock{kVsyncPeriod.count(), kTicksPerVsync};
static std::atomic<int64_t> g_vsync_shift{0};  // ns; written with g_flip_mutex held
static int64_t vsync_clock_now() {  // ns since the epoch on the vsync's clock (the game's clock when it runs faster)
    if (!game_clock::shifted()) return (std::chrono::steady_clock::now() - g_vsync_epoch).count();
    const auto epoch = std::chrono::duration_cast<std::chrono::nanoseconds>(g_vsync_epoch.time_since_epoch()).count();
    return game_clock::sample().guest - epoch;
}
static uint64_t vsync_index() {  // in ticks
    return kVsyncClock.index(vsync_clock_now(), g_vsync_shift.load(std::memory_order_relaxed));
}
static uint64_t vsync_granule() {  // ticks per vsync at the current rate: 4 (30/60 fps), 6 (40), 2 (90, 120), 1 (240)
    return interp::vsync_granule_ticks();
}
static std::chrono::steady_clock::time_point tick_time(uint64_t tick) {
    const auto at = std::chrono::nanoseconds(kVsyncClock.time(tick, g_vsync_shift.load(std::memory_order_relaxed)));
    if (!game_clock::shifted())
        return g_vsync_epoch + at;
    const auto sample = game_clock::sample();
    const auto target = g_vsync_epoch + at;
    const auto left = std::chrono::duration_cast<std::chrono::nanoseconds>(target.time_since_epoch()).count() - sample.guest;
    return std::chrono::steady_clock::time_point(std::chrono::nanoseconds(sample.host + std::max<int64_t>(0, (left + sample.rate - 1) / sample.rate)));
}
// Step slots (vsync_pacing.h): with paced frame interpolation (60, 120 and 240 fps) a logic step's
// first frame is due on its step's slot (ns on the vsync's clock, -1: none), two vsyncs after the
// previous step's
static int64_t g_step_slot = -1;  // g_flip_mutex held
static bool step_slots() { return interp::paced_step_schedule(); }
static int64_t step_ns() {  // the frames of a step, one (virtual) vsync each: the game's swap interval, two vsyncs
    return kVsyncClock.granule_ns(interp::step_ticks(g_swap_interval));
}
// the first tick at which this flip may execute: `swap interval` vsyncs after the previous flip, and
// a step's first frame not before its step's slot. (On hardware also the vsync after its swap, which
// is the same for a swap made before that tick; a later swap, a frame that missed its vsync, flips
// as soon as it is ready: vsync_pacing.h.)
static uint64_t flip_due(const PendingFlip& f) {
    const uint64_t g = vsync_granule();
    const uint64_t due = g_last_flip_vsync + interp::effective_swap_interval(g_swap_interval) * g;
    if (!f.step || !step_slots()) return due;
    return vsync_pacing::step_due(kVsyncClock, due, g_step_slot, g_vsync_shift.load(std::memory_order_relaxed), g);
}
// paced interpolation (interp.cpp): a logic pass more than a step late drops the schedule (the next
// logic frame starts a new one)
void gx2::drop_step_slot() {
    std::lock_guard<std::mutex> lk(g_flip_mutex);
    g_step_slot = -1;
}
// paced interpolation (interp.cpp): when the next logic step's frame is due, if there is a slot
bool gx2::next_step_time(std::chrono::steady_clock::time_point& at) {
    std::lock_guard<std::mutex> lk(g_flip_mutex);
    if (g_step_slot < 0 || !step_slots()) return false;
    at = tick_time(vsync_pacing::slot_tick(kVsyncClock, g_step_slot, g_vsync_shift.load(std::memory_order_relaxed), vsync_granule()));
    return true;
}
// paced interpolation at 40 fps (interp.cpp): the frames the next logic step has before the step
// after it is due (1 or 2), 0 without a slot
int gx2::step_frames() {
    std::lock_guard<std::mutex> lk(g_flip_mutex);
    if (g_step_slot < 0 || !step_slots()) return 0;
    return vsync_pacing::step_frames(kVsyncClock, g_step_slot, step_ns(), g_vsync_shift.load(std::memory_order_relaxed), vsync_granule());
}
// Uncapped (gx2.h): debug, to see how fast the renderer can go; GPU completion ordering is kept
static std::atomic<int> g_uncapped{-1};  // -1: not read from the environment yet
bool gx2::uncapped() {
    int v = g_uncapped.load(std::memory_order_relaxed);
    if (v < 0) {
        const char* any = getenv("WWHD_UNCAPPED");
        const char* vk = getenv("WWHD_VK_UNCAPPED");
        v = (any && !strcmp(any, "1")) || (vk && !strcmp(vk, "1") && render::vulkan()) ? 1 : 0;
        int expected = -1;
        g_uncapped.compare_exchange_strong(expected, v);
        v = g_uncapped.load(std::memory_order_relaxed);
    }
    return v == 1;
}
void gx2::set_uncapped(bool on) {
    if (uncapped() == on) return;
    g_uncapped = on ? 1 : 0;
    LOG("[gx2] uncapped %s", on ? "on (debug: no frame limit, no vsync; the game runs faster than real time)" : "off");
}
// Fast Forward has a selected rate even when debug uncapped is selected: remove
// only the host presentation limit, retaining the accelerated virtual-vsync waits.
static bool uncapped_benchmark() { return gx2::uncapped() && !mods::fast_forward_active(); }

// debug: WWHD_LOG_FLIP_PACING=1 logs, every 300 flips, the intervals between flips (the frame times
// the game sees) and what the flips waited for
static void log_flip_pacing(const PendingFlip& f) {
    static const bool on = getenv("WWHD_LOG_FLIP_PACING") != nullptr;
    if (!on) return;
    using clk = std::chrono::steady_clock;
    static clk::time_point last{};
    static std::vector<float> intervals;
    static double waitSum = 0;
    const auto now = clk::now();
    if (last != clk::time_point{}) intervals.push_back(std::chrono::duration<float, std::milli>(now - last).count());
    last = now;
    waitSum += std::chrono::duration<double, std::milli>(now - f.at).count();
    if (intervals.size() < 300) return;
    std::vector<float> v = intervals;
    std::sort(v.begin(), v.end());
    double sum = 0;
    int over25 = 0, over34 = 0;
    for (float x : v) { sum += x; over25 += x > 25; over34 += x > 34; }
    LOG("[gx2 flips] %.1f flips/s, interval p50 %.2f p95 %.2f p99 %.2f max %.2f ms, >25 ms %d, >34 ms %d of %zu; swap to flip %.2f ms",
        1000.0 * v.size() / sum, v[v.size() / 2], v[v.size() * 95 / 100], v[v.size() * 99 / 100], v.back(), over25, over34, v.size(),
        waitSum / v.size());
    intervals.clear();
    waitSum = 0;
}
// debug: WWHD_TRACE_FLIPS=file writes a line per flip: when it executed, when its frame was
// swapped, when it was due (steady clock, ms), the tick it was due on and the tick it counts as
// (they differ when it moved the grid), whether it was an in-between frame, and the granule. With
// WWHD_TRACE_STEPS (interp.cpp) for the frame pacing at 120/240 fps.
static FILE* trace_flips_file() {
    static FILE* out = getenv("WWHD_TRACE_FLIPS") ? fopen(getenv("WWHD_TRACE_FLIPS"), "w") : nullptr;
    return out;
}
static void trace_flip(const PendingFlip& f, std::chrono::steady_clock::time_point dueAt, uint64_t due, uint64_t at) {
    FILE* out = trace_flips_file();
    if (!out) return;
    const auto ms = [](std::chrono::steady_clock::time_point t) { return std::chrono::duration<double, std::milli>(t.time_since_epoch()).count(); };
    fprintf(out, "%.3f %.3f %.3f %llu %llu %d %d\n", ms(std::chrono::steady_clock::now()), ms(f.at), ms(dueAt), (unsigned long long)due,
            (unsigned long long)at, int(!f.step), int(vsync_granule()));
}
#ifdef WWHD_DECOMP_FAST
// drawoff c2 (drawoff::flip_time): when the render thread finished each frame (vsync clock), so a flip the game notices
// only at its next GX2 call counts at the time it could have executed
static std::atomic<uint64_t> g_done_id[64];
static std::atomic<int64_t> g_done_t[64];
static void note_frames_done() {  // render thread, after a swap
    static uint64_t last = 0;
    const uint64_t v = render::frames_completed();
    if (v <= last) return;
    const int64_t t = vsync_clock_now();
    for (uint64_t k = std::max(last + 1, v >= 63 ? v - 63 : 0); k <= v; ++k) {
        g_done_t[k % 64].store(t, std::memory_order_relaxed);
        g_done_id[k % 64].store(k, std::memory_order_release);
    }
    last = v;
}
static bool frame_done_time(uint64_t swap, int64_t& t) {
    if (g_done_id[swap % 64].load(std::memory_order_acquire) != swap) return false;
    t = g_done_t[swap % 64].load(std::memory_order_relaxed);
    return g_done_id[swap % 64].load(std::memory_order_acquire) == swap;
}
#endif
static void update_flips() {  // g_flip_mutex held
    static const bool observeDeadlines = present_observer::enabled();
    uint64_t now = vsync_index();
    while (!g_pending_flips.empty()) {
        const uint64_t due = flip_due(g_pending_flips.front());
        if ((!uncapped_benchmark() && due > now) || render::frames_completed() < g_pending_flips.front().swap) break;
        uint64_t at = now / vsync_granule() * vsync_granule();
        // Preserve the actual scheduler target BEFORE this flip may move its grid.
#ifdef WWHD_VK_SMOOTH
        const bool breakdown = gfxvk::frame_breakdown::enabled();  // (gfx/vulkan/frame_breakdown.h)
#else
        constexpr bool breakdown = false;
#endif
        const auto dueAt = (trace_flips_file() || observeDeadlines || breakdown) ? tick_time(due) : std::chrono::steady_clock::time_point{};
        const int64_t shiftBefore = observeDeadlines ? g_vsync_shift.load(std::memory_order_relaxed) : 0;
        if (!uncapped_benchmark()) {  // on its vsync, or late: then the grid may move (vsync_pacing.h)
            int64_t shift = g_vsync_shift.load(std::memory_order_relaxed);
            int64_t t = vsync_clock_now();
            const int64_t dueTime = kVsyncClock.time(due, shift);
#ifdef WWHD_DECOMP_FAST
            if (drawoff::flip_time()) {  // (the frame's render end, not before its due time)
                int64_t done;
                if (frame_done_time(g_pending_flips.front().swap, done)) t = std::min(t, std::max(dueTime, done));
            }
#endif
#ifdef WWHD_DECOMP_FAST
            // drawoff c2: a frame reaches the render thread a pass later (one swap in flight), so its flip may come up to a
            // frame later and keep the grid (drawoff::grid_keep_frames; WWHD_DRAWOFF_GRID_KEEP=0: off). Counted as missed
            // vsyncs, a third of the c2 flips moved the grid (0.5 % without c2), and every move re-rounded the next step
            // slots by up to a frame: the logic frames came unevenly (phone p99 30.6 ms against 25.4 without c2)
            at = vsync_pacing::flip_executed(kVsyncClock, shift, due, t, vsync_granule(),
                                             drawoff::grid_keep_frames() * kVsyncClock.granule_ns(vsync_granule()));
#else
            at = vsync_pacing::flip_executed(kVsyncClock, shift, due, t, vsync_granule());
#endif
            now = std::max(now, at);
            if (g_pending_flips.front().step) {  // the next step's slot
                const bool slotted = g_step_slot >= 0 && step_slots();
                g_step_slot = step_slots() ? vsync_pacing::next_slot(slotted ? g_step_slot : dueTime, t, step_ns(),
                                                                       kVsyncClock.granule_ns(vsync_granule())) : -1;
            }
            if (at == due && g_pending_flips.front().adjustment) {
                // Shift the grid and its next logic slot together, or slot_tick can round up
                // one whole frame. Never move a tick we already reached into the future.
                const int64_t delta = std::max<int64_t>(g_pending_flips.front().adjustment,
                                                        kVsyncClock.time(now, shift) - vsync_clock_now());
                shift += delta;
                if (g_step_slot >= 0) g_step_slot -= delta;
            }
            g_vsync_shift.store(shift, std::memory_order_relaxed);
        } else {
            g_step_slot = -1;
        }
        if (observeDeadlines)
            present_observer::scheduler_due(g_pending_flips.front().swap,
                std::chrono::duration_cast<std::chrono::nanoseconds>(dueAt.time_since_epoch()).count(),
                due, shiftBefore, g_vsync_shift.load(std::memory_order_relaxed), uint32_t(vsync_granule()),
                game_clock::shifted(), uncapped_benchmark());
#ifdef WWHD_VK_SMOOTH
        if (breakdown) {
            const auto ns = [](std::chrono::steady_clock::time_point t) {
                return int64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(t.time_since_epoch()).count()); };
            gfxvk::frame_breakdown::flip(g_pending_flips.front().swap, ns(g_pending_flips.front().at), ns(dueAt),
                                         ns(std::chrono::steady_clock::now()), !g_pending_flips.front().step);
        }
#endif
        log_flip_pacing(g_pending_flips.front());
        trace_flip(g_pending_flips.front(), dueAt, due, at);
        g_pending_flips.pop_front();
        g_last_flip_vsync = at;
        g_last_flip_time = timebase::simulation_now();
        g_flip_count++;
    }
}
// A flip whose vsync has come but whose frame is not ready yet (the game swapped late, or the
// renderer has not finished it): GX2WaitForVsync waits for that frame in short steps instead of
// sleeping to the next vsync, and returns when the flip has executed (vsync_pacing.h).
static bool late_flip_pending() {  // g_flip_mutex held
    if (g_pending_flips.empty()) return false;
    const auto& front = g_pending_flips.front();
    return flip_due(front) <= vsync_index() && render::frames_completed() < front.swap;
}
// GX2WaitForVsync's sleeps: hot_wait.h (WWHD_VSYNC_HOT_WAIT_US) spins the short ones
static uint64_t g_hot_waits = 0, g_hot_wait_ns = 0, g_cold_waits = 0;
// The default follows the frame rate mode, which Settings and the 6 key change while the game runs, so it is chosen
// per wait (game thread); each change of the applied value is logged with its reason.
static int64_t vsync_hot_wait_us() {  // 0: off
    static const char* const env = [] {  // null: not set
        const char* e = getenv("WWHD_VSYNC_HOT_WAIT_US");
        return e && *e ? e : nullptr;
    }();
    const char* why = env ? "WWHD_VSYNC_HOT_WAIT_US" : nullptr;  // (null: the off default of this device, not logged)
#ifdef WWHD_VK_SMOOTH
    const bool thirty = interp::mode() == 0;  // (gfx/vulkan/smooth_defaults.h)
    const int64_t v = gfxvk::smooth_defaults::vsync_hot_wait_applied_us(env, thirty);
    if (!env && gfxvk::smooth_defaults::vsync_hot_wait_us(false))
        why = thirty ? "phone / Steam Deck default off at 30 fps: no pacing gain there, the phone warms faster"
                     : "phone / Steam Deck default with frame interpolation";
#else
    const int64_t v = env ? std::max<int64_t>(0, atoll(env)) : 0;
#endif
    static int64_t logged = -1;
    if (v != logged) {
        if (why && v)  // (the first value too: which default applied and why)
            LOG("[gx2] hot vsync waits: GX2WaitForVsync waits up to %lld us spin instead of sleeping (%s)", (long long)v,
                why);
        else if (why)
            LOG("[gx2] hot vsync waits: off (%s)", why);
        logged = v;
    }
    return v;
}
// (END: the end of the whole wait, which decides; the late-flip polling parks in 250 us steps towards its deadline)
static void vsync_park(std::chrono::steady_clock::time_point tp, std::chrono::steady_clock::time_point end,
                       bool precise = false, void (*before_resume)() = nullptr) {
    const int64_t hot = vsync_hot_wait_us();
    if (!hot) return threads::park_sleep_until(tp, precise, before_resume);
    const auto now = std::chrono::steady_clock::now();
    if (end - now > std::chrono::microseconds(hot)) {
        ++g_cold_waits;
        return threads::park_sleep_until(tp, precise, before_resume);
    }
    threads::park_spin_until(tp, before_resume);
    ++g_hot_waits;
    if (tp > now) g_hot_wait_ns += uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(tp - now).count());
    static auto last = now;
    if (now - last >= std::chrono::seconds(30)) {
        LOG("[gx2] hot vsync waits: %llu spun (%.1f ms), %llu slept (longer than WWHD_VSYNC_HOT_WAIT_US) in %.0f s",
            (unsigned long long)g_hot_waits, g_hot_wait_ns / 1e6, (unsigned long long)g_cold_waits,
            std::chrono::duration<double>(now - last).count());
        g_hot_waits = g_hot_wait_ns = g_cold_waits = 0;
        last = now;
    }
}
static bool wait_for_late_flip(std::chrono::steady_clock::time_point deadline) {
    uint64_t flips;
    {
        std::lock_guard<std::mutex> lk(g_flip_mutex);
        flips = g_flip_count;
        update_flips();
        if (g_flip_count != flips) return true;
        if (!late_flip_pending()) return false;
    }
    constexpr auto kStep = std::chrono::microseconds(250);
    for (auto now = std::chrono::steady_clock::now(); now < deadline; now = std::chrono::steady_clock::now()) {
        vsync_park(std::min(deadline, now + kStep), deadline);
        std::lock_guard<std::mutex> lk(g_flip_mutex);
        update_flips();
        if (g_flip_count != flips) return true;
        if (!late_flip_pending()) return false;
    }
    return false;
}
#ifdef WWHD_HAS_VULKAN
static void ready_flip_before_resume() {
    bool needsSync;
    {
        std::lock_guard<std::mutex> lk(g_flip_mutex);
        if(g_pending_flips.empty()) return;
        const auto& front = g_pending_flips.front();
        const uint64_t at = flip_due(front);
        if(at > vsync_index()) return;
        needsSync = render::frames_completed() < front.swap;
    }
    if(needsSync) render_sync(kSyncFlip); // Core already released; no flip lock held.
    std::lock_guard<std::mutex> lk(g_flip_mutex);
    update_flips();
}
#endif

// Hang watchdog: when the game has not swapped a frame for 3 s, log what the render thread and every
// guest thread are doing (again every 15 s, at most 6 times per stall); the log file is written
// line by line, so the dump survives a force-stop. WWHD_NO_WATCHDOG=1 turns it off.
// Idea from SwitchWakerHD (thanks @Pulpparty / @depende3000).
static std::atomic<uint64_t> g_watch_swaps{0};
static void watchdog_thread() {
    host::set_thread_name("watchdog");
    uint64_t lastSwaps = g_watch_swaps.load();
    auto lastChange = std::chrono::steady_clock::now();
    auto nextReport = lastChange + std::chrono::seconds(3);
    int reports = 0;
    for (;;) {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        const auto now = std::chrono::steady_clock::now();
#ifdef __ANDROID__
        if (g_paused.load()) {
            lastChange = now;
            nextReport = now + std::chrono::seconds(3);
            continue;
        }
#endif
        const uint64_t swaps = g_watch_swaps.load(std::memory_order_relaxed);
        if (swaps != lastSwaps) {
            if (reports) LOG("[watchdog] frames again after %.1f s", std::chrono::duration<double>(now - lastChange).count());
            lastSwaps = swaps;
            lastChange = now;
            nextReport = now + std::chrono::seconds(3);
            reports = 0;
            continue;
        }
        if (now < nextReport || reports >= 6) continue;
        reports++;
        nextReport = now + std::chrono::seconds(15);
        size_t pending = 0;
        uint64_t issued = 0, done = 0;
        bool idle = false, locked = false;
        {
            std::unique_lock<std::mutex> lk(g_q_mutex, std::defer_lock);
            if ((locked = lk.try_lock())) {
                pending = g_q_pending.size();
                issued = g_fence_issued;
                done = g_fence_done;
                idle = g_q_waiting;
            }
        }
        if (locked)
            LOG("[watchdog] no frame for %.1f s (swap %llu). Render thread: %s; %zu command words queued; game syncs issued %llu, "
                "done %llu", std::chrono::duration<double>(now - lastChange).count(), (unsigned long long)swaps,
                idle ? "waiting for commands" : "executing", pending, (unsigned long long)issued, (unsigned long long)done);
        else
            LOG("[watchdog] no frame for %.1f s (swap %llu). Render queue locked", std::chrono::duration<double>(now - lastChange).count(),
                (unsigned long long)swaps);
        threads::dump_state();
#ifdef WWHD_DECOMP_FAST
        cheapib::watchdog_dump();  // (debug: the J3D pipeline's worker queues, cheapib.cpp)
#endif
    }
}

HLE(gx2, GX2Init) {
    static std::once_flag watchdog;
    std::call_once(watchdog, [] {
        const char* e = getenv("WWHD_NO_WATCHDOG");
        if (e && *e && strcmp(e, "0")) LOG("[watchdog] off (WWHD_NO_WATCHDOG)");
        else std::thread(watchdog_thread).detach();
    });
    set_default_state();
    LOG("[gx2] initialized (native GX2 -> %s)", render::api_name(render::active()));
    if(uncapped_benchmark())
        LOG("[gx2 benchmark] uncapped guest flips; GPU completion ordering retained; frame-based simulation accelerates while timebase/audio clocks remain real-time");
}

HLE(gx2, GX2SetupContextStateEx) {
    uint32 ctx = arg(c, 0);
    emit_host(OP_SETUP_CONTEXT, {ctx});
    set_default_state();
    // the context's "restore" display list lives inside the (0xA100 byte) context structure
    uint32 dl = ctx + 0x9800;
    uint32* w = (uint32*)mem::ptr(dl);
    w[0] = OP_SET_CONTEXT | (1u << 8);
    w[1] = ctx;
}
HLE(gx2, GX2SetContextState) { emit(OP_SET_CONTEXT, {arg(c, 0)}); }
HLE(gx2, GX2GetContextStateDisplayList) {
    if (arg(c, 1)) st32(arg(c, 1), arg(c, 0) + 0x9800);
    if (arg(c, 2)) st32(arg(c, 2), 8);
}

// ---------------------------------------------------------------- display lists
#ifdef WWHD_NATIVE_DRAW
static std::atomic<uint64_t> g_native_list_serial{1};
uint64_t native_draw::list_serial() { return g_native_list_serial.load(std::memory_order_relaxed); }
#define NATIVE_LIST_SERIAL() g_native_list_serial.fetch_add(1, std::memory_order_relaxed)
#else
#define NATIVE_LIST_SERIAL()
#endif
HLE(gx2, GX2BeginDisplayListEx) {
    NATIVE_LIST_SERIAL();
#ifdef WWHD_DECOMP_FAST
    if (drawoff::g_trace) drawoff::note_begin_list(c->lr);
    if (drawoff::lists_on()) drawoff::list_begin(arg(c, 0));  // (its vertex copies: drawoff/drawoff.h)
#endif
    if (Recording* rec = claim_rec()) {
        rec->start = rec->pos = arg(c, 0);
        rec->end = arg(c, 0) + arg(c, 1);
        g_rec_blocks[rec - g_recs].clear();
        g_rec_calls[rec - g_recs].clear();
        if (!rec->start) release_rec(rec);  // as before: a null list records nothing
    }
}
HLE(gx2, GX2EndDisplayList) {
    NATIVE_LIST_SERIAL();
#ifdef WWHD_DECOMP_FAST
    if (drawoff::lists_on()) {  // (its vertex ranges / copies: drawoff/drawoff.h)
        const Recording* r = recording();
        drawoff::list_end(r && r->start ? r->pos - r->start : 0);
    }
#endif
    uint32 size = 0;
    if (Recording* rec = recording()) {
        size = rec->pos - rec->start;
        if (submitted_uniforms_on() && rec->start) {
            const size_t slot = rec - g_recs;
            g_dl_index.publish(rec->start, size, g_rec_blocks[slot], g_rec_calls[slot]);
            g_rec_blocks[slot].clear();
            g_rec_calls[slot].clear();
        }
        if (rec->dropped) {
            static unsigned said = 0;
            if (said < 32 && ++said) LOG("[gx2] display list overflow at %08X (%u bytes): %u bytes of commands dropped%s", rec->start, rec->end - rec->start, rec->dropped,
                                         said == 32 ? " (no more of these lines)" : "");
        }
        release_rec(rec);
    }
    ret(c, size);
}
HLE(gx2, GX2GetCurrentDisplayList) {
    const Recording* rec = recording();
    const uint32 start = rec ? rec->start : 0;
    if (arg(c, 0)) st32(arg(c, 0), start);
    if (arg(c, 1)) st32(arg(c, 1), start ? rec->end - rec->start : 0);
    ret(c, start != 0);
}
// A list called while another is recorded runs with that one (its blocks are noted for it); a call
// from the command stream takes the blocks of the list as they are now with it (submitted_uniforms.h).
static void call_display_list(uint32 list, uint32 size) {
    NATIVE_LIST_SERIAL();
    if (Recording* rec = recording(); rec && rec->start) {
        if (submitted_uniforms_on()) g_rec_calls[rec - g_recs].push_back(list);
#ifdef WWHD_DECOMP_FAST
        if (drawoff::c2_notes()) drawoff::nested_call(list);  // (its vertex ranges join this list's: drawoff/drawoff.h)
#endif
        emit(OP_CALL, {list, size});
        return;
    }
#ifdef WWHD_DECOMP_FAST
    if (cheapib::drop_call(list, size)) return;  // (WWHD_CHEAPIB=9: a replayed painter's call)
    if (drawoff::g_trace) drawoff::note_call(list, size);
    if (drawoff::copies_on()) drawoff::list_call(list);  // (a list recorded with vertex copies in an earlier pass: drain)
    if (void* v = drawoff::vertex_snapshot(list, size)) {  // c2: the list's dynamic vertex ranges as they are now
        submitted::Snapshot* s = submit_snapshot(list, size);
        const uint64_t sp = uint64_t(uintptr_t(s)), vp = uint64_t(uintptr_t(v));
        emit_host(OP_SUBMITTED_UNIFORMS, {uint32(sp), uint32(sp >> 32), uint32(vp), uint32(vp >> 32)});
        emit(OP_CALL, {list, size});
        emit_host(OP_SUBMITTED_UNIFORMS, {});
        return;
    }
#endif
    submitted::Snapshot* s = submit_snapshot(list, size);
    if (s) emit_host(OP_SUBMITTED_UNIFORMS, {uint32(uintptr_t(s)), uint32(uint64_t(uintptr_t(s)) >> 32)});
    emit(OP_CALL, {list, size});
    if (s) emit_host(OP_SUBMITTED_UNIFORMS, {});
}
#ifdef WWHD_DECOMP_FAST
// drawoff c2 (gx2_resources.cpp GX2SetAttribBuffer outside lists): the bind's copy goes to the render thread in order
void gx2::drawoff_vertex_overlay(void* v) {
    if (!v) return;
    const uint64_t vp = uint64_t(uintptr_t(v));
    emit_host(OP_SUBMITTED_UNIFORMS, {0u, 0u, uint32(vp), uint32(vp >> 32), 1u});
}
#endif
HLE(gx2, GX2CallDisplayList) { NATIVE_COVERAGE(kCallList, c->lr, 1, arg(c, 0)); call_display_list(arg(c, 0), arg(c, 1)); }
HLE(gx2, GX2DirectCallDisplayList) { NATIVE_COVERAGE(kCallList, c->lr, 1, arg(c, 0)); call_display_list(arg(c, 0), arg(c, 1)); }

// ---------------------------------------------------------------- draws
// (native_coverage.h: a draw recorded into a display list counts as "list")
#ifdef WWHD_NATIVE_DRAW
#define COVERAGE_DRAW(count_, mesh_)                                                                              \
    do {                                                                                                          \
        if (native_draw::coverage::on()) {                                                                        \
            const Recording* r_ = recording();                                                                    \
            native_draw::coverage::op(r_ && r_->start ? native_draw::coverage::kList : native_draw::coverage::kDraw, \
                                      c->lr, count_, mesh_);                                                      \
        }                                                                                                         \
    } while (0)
#else
#define COVERAGE_DRAW(count_, mesh_) ((void)0)
#endif
HLE(gx2, GX2DrawEx) { COVERAGE_DRAW(arg(c, 1), arg(c, 2)); mod_actor_shadow_proof::draw_submitted(arg(c,1));emit(OP_DRAW, {arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)}); }
HLE(gx2, GX2DrawIndexedEx) { COVERAGE_DRAW(arg(c, 1), arg(c, 3)); mod_actor_shadow_proof::draw_submitted(arg(c,1));emit(OP_DRAW_INDEXED, {arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), arg(c, 5)}); }

// ---------------------------------------------------------------- clears and copies
static float farg(Cpu* c, int i) { return (float)c->f[1 + i].ps0; }
// Struct parameters are copied into the command (as GX2 encodes them into the command buffer):
// games reuse one GX2ColorBuffer/GX2DepthBuffer and change its view between calls, also while
// recording display lists that run later.
static void put_struct(std::vector<uint32>& p, uint32 addr, uint32 words) {
    size_t at = p.size();
    p.resize(at + words);
    if (addr) memcpy(&p[at], mem::ptr(addr), words * 4);
}
HLE(gx2, GX2ClearColor) {
    NATIVE_COVERAGE(kClear, c->lr, 1, 0);
    std::vector<uint32> p;
    put_struct(p, arg(c, 0), kColorBufferWords);
    for (int i = 0; i < 4; i++) p.push_back(fbits(farg(c, i)));
    emit(OP_CLEAR_COLOR, p.data(), (uint32)p.size());
}
HLE(gx2, GX2ClearDepthStencilEx) {
    NATIVE_COVERAGE(kClear, c->lr, 1, 0);
    std::vector<uint32> p;
    put_struct(p, arg(c, 0), kDepthBufferWords);
    p.insert(p.end(), {fbits(farg(c, 0)), arg(c, 1) & 0xFF, arg(c, 2)});
    emit(OP_CLEAR_DEPTH, p.data(), (uint32)p.size());
}
HLE(gx2, GX2ClearBuffersEx) {
    NATIVE_COVERAGE(kClear, c->lr, 1, 0);
    std::vector<uint32> p;
    put_struct(p, arg(c, 0), kColorBufferWords);
    put_struct(p, arg(c, 1), kDepthBufferWords);
    p.insert(p.end(), {fbits(farg(c, 0)), fbits(farg(c, 1)), fbits(farg(c, 2)), fbits(farg(c, 3)), fbits(farg(c, 4)),
                       arg(c, 2) & 0xFF, arg(c, 3)});
    emit(OP_CLEAR_BUFFERS, p.data(), (uint32)p.size());
}
HLE(gx2, GX2SetClearDepthStencil) {
    auto* db = (GX2::GX2DepthBuffer*)mem::ptr(arg(c, 0));
    db->clearDepth = farg(c, 0);
    db->clearStencil = arg(c, 1) & 0xFF;
}
HLE(gx2, GX2CopySurface) {
    NATIVE_COVERAGE(kCopy, c->lr, 1, 0);
    // debug: WWHD_COPYDBG=1 logs each copy as issued (thread, caller, source and destination images)
    static const bool dbg = getenv("WWHD_COPYDBG") != nullptr;
    if (dbg)
        LOG("[copydbg] issue t=%.3f thread %08X lr %08X src %08X img %08X dst %08X img %08X size %X", timebase::now() / (double)timebase::kTicksPerSec,
            threads::current_thread(), c->lr, arg(c, 0), ld32(arg(c, 0) + 0x24), arg(c, 3), ld32(arg(c, 3) + 0x24), ld32(arg(c, 3) + 0x20));
    std::vector<uint32> p;
    put_struct(p, arg(c, 0), kSurfaceWords);
    p.insert(p.end(), {arg(c, 1), arg(c, 2)});
    put_struct(p, arg(c, 3), kSurfaceWords);
    p.insert(p.end(), {arg(c, 4), arg(c, 5)});
    emit(OP_COPY_SURFACE, p.data(), (uint32)p.size());
    // The copy is complete when GX2CopySurface returns: the game uses the result (and frees the
    // surfaces) right away. agl's tile-mode conversion (027B5EEC) copies into a temporary surface,
    // OSBlockMoves it back and frees it at once; executed later on the render thread, the copy
    // wrote into the freed memory after the heap had reused it (boot crash: agl shader program
    // array 21EFE28C, program 0's +0x7c zeroed). Not for display lists (they run when called).
    if (Recording* rec = recording(); !rec || !rec->start) {
        BlockingScope b;
        render_sync(kSyncCopySurface);
    }
}
namespace interp { void dump_pass_copy(uint32_t lr, uint32_t target); }
HLE(gx2, GX2CopyColorBufferToScanBuffer) {
    NATIVE_COVERAGE(kCopy, c->lr, 1, 1);
    interp::dump_pass_copy(c->lr, arg(c, 1));  // (test aid WWHD_DUMP_PASS: the TV image's pass)
    std::vector<uint32> p;
    put_struct(p, arg(c, 0), kColorBufferWords);
    p.push_back(arg(c, 1));
    emit(OP_COPY_TO_SCAN, p.data(), (uint32)p.size());
}
HLE(gx2, GX2ExpandAAColorBuffer) { NATIVE_COVERAGE(kExpand, c->lr, 1, 0); emit(OP_EXPAND_COLOR, {arg(c, 0)}); }
HLE(gx2, GX2ExpandDepthBuffer) { NATIVE_COVERAGE(kExpand, c->lr, 1, 1); emit(OP_EXPAND_DEPTH, {arg(c, 0)}); }
HLE(gx2, GX2Invalidate) { emit(OP_INVALIDATE, {arg(c, 0), arg(c, 1), arg(c, 2)}); }

// ---------------------------------------------------------------- submission and presentation
HLE(gx2, GX2Flush) { emit_host(OP_FLUSH, {}); }
HLE(gx2, GX2DrawDone) {
    BlockingScope b;
    emit_host(OP_DRAW_DONE, {});
#ifdef WWHD_DECOMP_FAST
    if (drawoff::g_census) drawoff::census_dd();
    if (drawoff::defer_draw_done(c->lr)) {  // (WWHD_DRAWOFF=1: waited for before the next painter)
        ret(c, 1);
        return;
    }
#endif
    render_sync(kSyncDrawDone);
#ifdef WWHD_DECOMP_FAST
    if (drawoff::g_census) drawoff::draw_done_returned();
#endif
    ret(c, 1);
}
namespace dtrace { void on_swap(uint64_t swap, uint64_t steps); }
namespace test_aids { uint64_t origin_step(); }  // test_aids.cpp: the scenario origin (0 before it)
HLE(gx2, GX2SwapScanBuffers) {
#ifdef WWHD_DECOMP_FAST
    if (drawoff::g_trace || drawoff::g_census) drawoff::note_swap();
#endif
#ifdef WWHD_NATIVE_DRAW
    if (native_draw::coverage::on()) native_draw::coverage::swap();
    native_draw::j3ddesc::game_swap();
#endif
    const uint64_t watchSwap = g_watch_swaps.fetch_add(1, std::memory_order_relaxed) + 1;
    // test aid for the watchdog: WWHD_TEST_HANG_AT=<swap>:<seconds> stops the game's thread in that swap
    static const std::pair<uint64_t, unsigned> hangAt = [] {
        const char* e = getenv("WWHD_TEST_HANG_AT");
        unsigned long long at = 0;
        unsigned secs = 0;
        if (e && sscanf(e, "%llu:%u", &at, &secs) == 2) return std::pair<uint64_t, unsigned>{at, secs};
        return std::pair<uint64_t, unsigned>{0, 0};
    }();
    if (hangAt.first && watchSwap == hangAt.first) {
        LOG("[test] WWHD_TEST_HANG_AT: the game's thread stops for %u s at swap %llu", hangAt.second, (unsigned long long)watchSwap);
        std::this_thread::sleep_for(std::chrono::seconds(hangAt.second));
    }
    // debug: WWHD_TRACE_SWAP=n logs the guest call chain of the first n swaps
    static int trace = getenv("WWHD_TRACE_SWAP") ? atoi(getenv("WWHD_TRACE_SWAP")) : 0;
    if (trace > 0) {
        trace--;
        char buf[256];
        int n = snprintf(buf, sizeof buf, "[gx2] swap from lr=%08X", c->lr);
        uint32_t sp = c->r[1];
        for (int i = 0; i < 8 && sp; i++) {
            uint32_t prev = ld32(sp);
            if (!prev || prev <= sp) break;
            n += snprintf(buf + n, sizeof buf - n, " <- %08X", ld32(prev + 4));
            sp = prev;
        }
        LOG("%s", buf);
    }
    gfx::display_read_gamepad_ui(); // read-only; no guest reads outside auto, a pending pause view or the mouse hosts' menu watch
    float a = aspect::on_swap();  // aspect ratio of the next frame (game projections, render targets)
    uint32 ab;
    memcpy(&ab, &a, 4);
    // the frame drew no new logic step (an interpolation hold pass): for the render-thread profiler
    static uint64_t lastSteps = ~0ull;
    const uint64_t steps = interp::logic_steps();
    const bool hold = steps == lastSteps;
    lastSteps = steps;
    {
        static const bool load = getenv("WWHD_TEST_GAME_LOAD_MS") != nullptr;
        if (load) test_frame_load("WWHD_TEST_GAME_LOAD_MS", hold);
    }
    // Opt-in correctness capture: select the guest frame before it enters
    // the asynchronous render queue. Renderer-frame parity is not a game clock.
    static const char* captureCounter = getenv("WWHD_TEST_CAPTURE_LOAD_COUNTER");
    static const char* captureStep = getenv("WWHD_TEST_CAPTURE_LOAD_STEP");
    bool capture = false;
    // the last full-state load; without one, a portable state's first frame in its stage (fixed seed)
    const bool fullLoad = ss::last_load_frame() != 0;
    const uint64_t loaded = fullLoad ? ss::last_load_frame() : ss::seeded_arrival_frame();
    if ((captureCounter || captureStep) && loaded) {
        static uint64_t capturedLoad = 0;
        const uint32_t counter = ld32(GD(0x101FF560));
        const uint64_t offset = captureStep ? steps - (fullLoad ? ss::last_load_step() : ss::seeded_arrival_step())
                                            : uint32_t(counter - (fullLoad ? ss::last_load_counter() : ss::seeded_arrival_counter()));
        const uint64_t target = strtoull(captureStep ? captureStep : captureCounter, nullptr, 10);
        if (capturedLoad != loaded && !hold && offset == target) {
            capturedLoad = loaded;
            capture = true;
            LOG("[test] capture at loaded %s +%llu (game counter %08X), full pass",
                captureStep ? "logic step" : "game counter",(unsigned long long)offset,counter);
        }
    }
    static const bool observeSwap = present_observer::enabled();
    uint64_t observedSwap = 0;
    // even frame delivery (interp.h frame_interval_ns): the frame's intended distance to the
    // previous one travels with its swap (ns; 0: present it as soon as it is ready)
    const uint32_t interval = uncapped_benchmark() ? 0u : uint32_t(std::clamp<int64_t>(interp::frame_interval_ns(), 0, 1'000'000'000));
    if (observeSwap) {
        std::lock_guard<std::mutex> lk(g_flip_mutex);
        if (g_swap_count == UINT64_MAX) present_observer::fail("diagnostic swap ID overflow");
        else observedSwap = g_swap_count + 1;
    }
    // test aid WWHD_DUMP_PASS (gfx/capture_schedule.h): the frame dump is chosen here, on the pass that drew it,
    // and travels with the swap (word 6: step + 1); the renderers then dump only this
    static const int dumpPass = gfx::capture_schedule::pass_select(getenv("WWHD_DUMP_PASS"));
    if (dumpPass != -2) {
        static const auto dumpSteps = gfx::capture_schedule::parse(getenv("WWHD_DUMP_FRAMES"));
        // WWHD_DUMP_PASS_ORIGIN=1: steps counted from the scenario origin (nothing before it): the same steps of the
        // scenario in every run, wherever a state load lands
        static const bool fromOrigin = fixed_seed::enabled_value(getenv("WWHD_DUMP_PASS_ORIGIN"));
        uint64_t drawn = 0, at = 0;
        bool due = interp::dump_pass_take(dumpPass, &drawn);  // (the image's pass and step: interp.cpp)
        if (due && fromOrigin) {
            const uint64_t origin = test_aids::origin_step();
            due = origin && drawn >= origin;
            at = drawn - origin;
        } else if (due) {
            at = fixed_seed::step_clock() ? fixed_seed::script_frame(0) - (steps - drawn) : drawn;
        }
        due = due && gfx::capture_schedule::contains(dumpSteps, at);
        emit_host(OP_SWAP, {ab, hold ? 1u : 0u, capture ? 1u : 0u, uint32_t(observedSwap), uint32_t(observedSwap >> 32),
                            interval, due ? uint32_t(at + 1) : 0u});
    } else if (observeSwap) {
        // Explicit ID travels with this command; never sample mutable producer
        // counters or drawable-acquisition timing on the render thread.
        emit_host(OP_SWAP, {ab, hold ? 1u : 0u, capture ? 1u : 0u,
                           uint32_t(observedSwap), uint32_t(observedSwap >> 32), interval});
    } else if (interval) emit_host(OP_SWAP, {ab, hold ? 1u : 0u, capture ? 1u : 0u, 0u, 0u, interval});
    else if (capture) emit_host(OP_SWAP, {ab, hold ? 1u : 0u, 1u});
    else emit_host(OP_SWAP, {ab, hold ? 1u : 0u});
    int32_t adjustment = 0;
#if defined(__ANDROID__) && defined(WWHD_VK_SMOOTH) && WWHD_DECOMP
    // Take the frame's mode here, before the next step can switch to or from 30 Hz.
    if (interval == kVsyncClock.period && wwhd_t60_steps == 2 && !game_clock::shifted()) {
        const int64_t ns = gfxvk::display_timing::single_refresh_interval();
        if (ns) adjustment = int32_t(kVsyncClock.period - ns);
    }
#endif
    {
        std::lock_guard<std::mutex> lk(g_flip_mutex);
        update_flips();
        g_swap_count++;
        if (observeSwap && (!observedSwap || observedSwap != g_swap_count))
            present_observer::fail("diagnostic swap ID ordering/reset mismatch");
        g_pending_flips.push_back({g_swap_count, std::chrono::steady_clock::now(), !hold, adjustment});
    }
#ifdef WWHD_DECOMP_FAST
    g_c2_swapped = true;
    drawoff::note_swap_script(g_swap_count, ld32(GD(0x101FF560)));  // (test: dump names, drawoff.h; mTimer)
#endif
    if (latency_test::on()) latency_test::game_swap(g_swap_count);  // (test: latency_test.h)
    // depth peeks of this frame (the sun's glare test) are answered before the game's next step reads
    // them, as on the Wii U (gfx/depth_peek.h)
    gfx::depth_peek::wait_answered();
    dtrace::on_swap(g_swap_count, steps);
    // debug: WWHD_LOG_SLOW_SWAP=ms logs swaps that came more than ms after the previous one
    static const double slow_ms = getenv("WWHD_LOG_SLOW_SWAP") ? atof(getenv("WWHD_LOG_SLOW_SWAP")) : 0;
    if (slow_ms > 0) {
        static auto prev = std::chrono::steady_clock::now();
        auto now = std::chrono::steady_clock::now();
        double ms = std::chrono::duration<double, std::milli>(now - prev).count();
        prev = now;
        if (ms > slow_ms) LOG("[gx2] slow swap %llu: %.1f ms", (unsigned long long)g_swap_count, ms);
    }
    // Console/file output is synchronous: routine performance reporting must not
    // introduce a stall on the game thread during ordinary play.
    static const bool report_stats = getenv("WWHD_VK_STATS") || getenv("WWHD_LOG_FLIP_PACING") || getenv("WWHD_SCHED_STATS");
    if (report_stats && g_swap_count % 300 == 1) {
        static auto last = std::chrono::steady_clock::now();
        auto now = std::chrono::steady_clock::now();
        double s = std::chrono::duration<double>(now - last).count();
        last = now;
        LOG("[gx2] frame %llu, %.1f swaps/s, swap interval %u", (unsigned long long)g_swap_count, 300 / s, g_swap_interval);
        if (getenv("WWHD_SCHED_STATS")) threads::report_sched();
    }
#ifdef __ANDROID__
    // Let guest workers (including AX callbacks) park after submitting this frame.
    // The SDL and render threads stay live. Co-op must keep ticking.
    if (!g_backgrounded.load()) return;
#if WWHD_ONLINE
    if (mods::coop::net::role() != mods::coop::net::Role::kOff) return;
#endif
    if (threads::request_freeze()) {
        g_paused = true;
        wake_for_background_trim();  // a trim may have arrived after the last swap
        g_backgrounded.wait(true);
        g_paused = false;
    }
    threads::thaw();
#endif
}
HLE(gx2, GX2GetSwapStatus) {
    std::lock_guard<std::mutex> lk(g_flip_mutex);
    update_flips();
#ifdef WWHD_DECOMP_FAST
    // drawoff c2 (drawoff/drawoff.h): one swap in flight counts as flipped, so sead's waitForSwap ends with the
    // flips one swap behind (the cap); further behind, the game waits as before
    if (const uint32_t ahead = drawoff::swaps_ahead(); ahead && g_swap_count > g_flip_count && g_swap_count - g_flip_count <= ahead) {
        drawoff::c2_note(1);
        if (arg(c, 0)) st32(arg(c, 0), (uint32)(g_flip_count + g_count_offset));
    } else
#endif
    if (arg(c, 0)) st32(arg(c, 0), (uint32)(g_swap_count + g_count_offset));
    if (arg(c, 1)) st32(arg(c, 1), (uint32)(g_flip_count + g_count_offset));
    if (arg(c, 2)) st64(arg(c, 2), timebase::to_guest(g_last_flip_time));
    if (arg(c, 3)) st64(arg(c, 3), timebase::guest_now());
}
HLE(gx2, GX2SetSwapInterval) { g_swap_interval = std::max<uint32>(arg(c, 0), 1); }
HLE(gx2, GX2WaitForVsync) {
#ifdef WWHD_VK_SMOOTH
    struct VsyncRow {  // (gfx/vulkan/frame_breakdown.h)
        int64_t start = gfxvk::frame_breakdown::enabled() ? int64_t(gfxvk::frame_breakdown::now_ns()) : 0;
        ~VsyncRow() { if (start) gfxvk::frame_breakdown::game_vsync(start, int64_t(gfxvk::frame_breakdown::now_ns())); }
    } vsyncRow;
#endif
    if(uncapped_benchmark()) {
        BlockingScope b;
        // The queue fence follows earlier swaps, whose presentation path waits
        // for GPU completion. Never wait while holding the flip mutex.
        render_sync(kSyncVsyncUncapped);
        std::lock_guard<std::mutex> lk(g_flip_mutex);
        update_flips();
        return;
    }
#ifdef WWHD_DECOMP_FAST
    // (c2: the part of the wait before the awaited flip is due, the display's pacing, leaves interp's pass cost,
    // drawoff.h take_flip_wait_ns. The part after it, a frame the render thread has not finished yet, is the pass's
    // cost: left out too, a render thread slower than the game hid its frames' cost, interp planned in-between frames
    // that did not fit and the logic steps came late: 28.9 steps a second on the phone.)
    struct C2FlipWait {
        int64_t t = 0, due = INT64_MAX;  // due: when the oldest pending flip is due (none: the whole wait is pacing)
        C2FlipWait() {
            if (!drawoff::c2()) return;
            t = steady_ns();
            std::lock_guard<std::mutex> lk(g_flip_mutex);
            if (drawoff::render_cost() && !g_pending_flips.empty())  // (WWHD_DRAWOFF_RENDER_COST=0: all left out)
                due = std::chrono::duration_cast<std::chrono::nanoseconds>(
                          tick_time(flip_due(g_pending_flips.front())).time_since_epoch()).count();
        }
        ~C2FlipWait() { if (t) drawoff::add_flip_wait_ns(std::clamp<int64_t>(due - t, 0, steady_ns() - t)); }
    } c2FlipWait;
    // drawoff c2 (drawoff/drawoff.h): the first vsync wait after a swap (sead's waitForSwap) returns at once while
    // the flips are at most one swap behind; any further wait is the vsync wait it always was
    if (g_c2_swapped) {
        g_c2_swapped = false;
        if (const uint32_t ahead = drawoff::swaps_ahead()) {
            std::lock_guard<std::mutex> lk(g_flip_mutex);
            update_flips();
            if (g_swap_count - g_flip_count <= ahead) {
                drawoff::c2_note(0);
                return;
            }
        }
    }
#endif
#ifdef WWHD_HAS_VULKAN
    static const bool readyFlipWait = [] {
        const char* value = getenv("WWHD_VK_READY_FLIP_WAIT");
        return render::vulkan() && value && !strcmp(value, "1");
    }();
    if(readyFlipWait) {
        bool eligible = false, needsSync = false;
        {
            std::lock_guard<std::mutex> lk(g_flip_mutex);
            if(!g_pending_flips.empty()) {
                const auto& front = g_pending_flips.front();
                const uint64_t at = flip_due(front);
                eligible = at <= vsync_index();
                if(eligible) needsSync = render::frames_completed() < front.swap;
            }
        }
        if(eligible) {
            if(needsSync) {
                BlockingScope b;
                render_sync(kSyncVsyncFlip); // Queued swap completion; never hold flip mutex.
            }
            std::lock_guard<std::mutex> lk(g_flip_mutex);
            update_flips(); // Retains minimum interval and FIFO GPU guards.
            return;
        }
    }
#endif
    static const bool preciseSleep = [] {
#ifdef WWHD_HAS_VULKAN
        // Vulkan renderer's pacing (docs/vulkan.md); the Metal renderer keeps plain sleeping
        if (!render::vulkan()) return false;
        const char* value = getenv("WWHD_VSYNC_PRECISE");
#ifdef __APPLE__
        // Avoid the measured macOS sleep overshoot; explicit zero opts out.
        return !value || atoi(value) != 0;
#else
        return value && atoi(value) != 0;
#endif
#else
        return false;
#endif
    }();
    const uint64_t granule = vsync_granule();
    const auto deadline = tick_time((vsync_index() / granule + 1) * granule);  // the next (virtual) vsync
    if (wait_for_late_flip(deadline)) return;
#ifdef WWHD_HAS_VULKAN
    static const bool readyFlipPark = [] {
        const char* value = getenv("WWHD_VK_READY_FLIP_PARK");
        return render::vulkan() && value && !strcmp(value, "1");
    }();
    vsync_park(deadline, deadline, preciseSleep,
        readyFlipPark ? ready_flip_before_resume : nullptr);
#else
    vsync_park(deadline, deadline, preciseSleep);
#endif
    std::lock_guard<std::mutex> lk(g_flip_mutex);
    update_flips();
    static uint64_t calls = 0;
    if (getenv("WWHD_LOG_VSYNC") && ++calls % 60 == 0)
        LOG("[gx2] vsync %llu: swaps %llu flips %llu pending %zu", (unsigned long long)vsync_index(),
            (unsigned long long)g_swap_count, (unsigned long long)g_flip_count, g_pending_flips.size());
}

// scan buffers: the game renders into its own color buffers and copies to "scan buffers";
// the renderer presents whatever was copied to the TV target.
// (buffer, size, mode, surfaceFormat, bufferingMode): an sRGB format means scan-out applies the encoding
HLE(gx2, GX2SetTVBuffer) {
    LOG("[gx2] TV buffer format %X", arg(c, 3));
    render::set_tv_format(arg(c, 3), true);
}
HLE(gx2, GX2SetDRCBuffer) { render::set_tv_format(arg(c, 3), false); }
HLE(gx2, GX2SetTVScale) {}
HLE(gx2, GX2SetDRCScale) {}
HLE(gx2, GX2SetTVEnable) {}
HLE(gx2, GX2SetDRCEnable) {}
HLE(gx2, GX2CalcTVSize) {
    // (mode, format, bufferingMode, uint32* size, bool* scaleNeeded)
    uint32 mode = arg(c, 0), buffers = std::max<uint32>(arg(c, 2), 1);
    uint32 w = mode >= 5 ? 1920 : mode <= 2 ? 854 : 1280, h = mode >= 5 ? 1080 : mode <= 2 ? 480 : 720;
    st32(arg(c, 3), w * h * 4 * buffers);
    st32(arg(c, 4), 0);
}
HLE(gx2, GX2CalcDRCSize) {
    st32(arg(c, 3), 854 * 480 * 4 * std::max<uint32>(arg(c, 2), 1));
    st32(arg(c, 4), 0);
}

// ---------------------------------------------------------------- misc queries
HLE(gx2, GX2TempGetGPUVersion) { ret(c, 2); }
HLE(gx2, GX2CalcGeometryShaderInputRingBufferSize) { ret(c, arg(c, 0) * 4 * 0x1000); }
HLE(gx2, GX2CalcGeometryShaderOutputRingBufferSize) { ret(c, arg(c, 0) * 4 * 0x1000); }
HLE(gx2, GX2CalcFetchShaderSizeEx) {
    uint32 n = arg(c, 0);
    uint32 cf = ((((n + 15) / 16) + 1) * 8 + 0xF) & ~0xFu;
    ret(c, std::max<uint32>(cf + n * 16, 16 + n * 16));
}
HLE(gx2, GX2GPUTimeToCPUTime) { ret64(c, arg64(c, 3)); }
HLE(gx2, GX2SampleTopGPUCycle) { if (arg(c, 0)) st64(arg(c, 0), timebase::guest_now()); }
HLE(gx2, GX2SampleBottomGPUCycle) { if (arg(c, 0)) st64(arg(c, 0), timebase::guest_now()); }

// ---------------------------------------------------------------- save states

// the game is frozen between frames: finish all queued GPU work and let pending flips execute, so no
// command reads guest memory while it is replaced and the swap/flip counts agree
void gx2_ss_drain() {
    emit_host(OP_DRAW_DONE, {1});  // full GPU wait, also with lazy DrawDone
    render_sync(kSyncSaveState);
    for (int i = 0; i < 300; i++) {
        {
            std::lock_guard<std::mutex> lk(g_flip_mutex);
            update_flips();
            if (g_pending_flips.empty()) return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    LOG("[savestate] flips still pending after 300 ms");
}

void gx2_ss_save(ss::Writer& w) {
    std::lock_guard<std::recursive_mutex> lk(g_exec_mutex);
    sync_shadow();
    w.u32(kNumRegs);
    w.bytes(g_regs, sizeof g_regs);
    uint32 active = 0;
    std::vector<uint32> keys;
    for (auto& [k, v] : g_contexts) {
        keys.push_back(k);
        if (g_shadow == v.data()) active = k;
    }
    std::sort(keys.begin(), keys.end());
    w.u32((uint32)keys.size());
    for (uint32 k : keys) {
        w.u32(k);
        w.u32((uint32)g_contexts[k].size());
        w.bytes(g_contexts[k].data(), g_contexts[k].size() * 4);
    }
    w.u32(active);
    w.u32(g_swap_interval);
    std::lock_guard<std::mutex> fl(g_flip_mutex);
    w.u64(g_swap_count + g_count_offset);
}

bool gx2_ss_validate(ss::Reader r, std::string& why) {
    if (!ss::metadata::gx2(r,kNumRegs)) { why = "corrupt gx2 section"; return false; }
    return true;
}

bool gx2_ss_check(ss::Reader r, std::string& why) {
    if (!gx2_ss_validate(r,why)) return false;
    if (r.u32() != kNumRegs) { why = "GX2 register file size differs"; return false; }
    return r.ok;
}

void gx2_ss_load(ss::Reader& r) {
    std::lock_guard<std::recursive_mutex> lk(g_exec_mutex);
    r.u32();
    r.bytes(g_regs, sizeof g_regs);
    forward::note(0, g_regs, kNumRegs);
    g_register_blocks = {};
    g_register_blocks.include(g_regs);
    g_contexts.clear();
    uint32 n = r.u32();
    for (uint32 i = 0; i < n && r.ok; i++) {
        uint32 k = r.u32(), words = r.u32();
        auto& v = g_contexts[k];
        v.resize(words);
        r.bytes(v.data(), (size_t)words * 4);
        if (words == kNumRegs) g_register_blocks.include(v.data());
    }
    uint32 active = r.u32();
    auto it = g_contexts.find(active);
    g_shadow = active && it != g_contexts.end() ? it->second.data() : nullptr;
    g_shadow_lazy = false;
    g_shadow_prim = g_shadow ? g_shadow[uint32(REGADDR::VGT_PRIMITIVE_TYPE)] : g_regs[uint32(REGADDR::VGT_PRIMITIVE_TYPE)];
    g_shader_state_gen++;
    bump_all_vk_stage_gens();
    note_full_state_change();
    g_swap_interval = std::max<uint32>(r.u32(), 1);
    stereo::layoutDrawDepth = 0;
    uint64_t guest_swaps = r.u64();
    {
        std::lock_guard<std::mutex> fl(g_flip_mutex);
        g_count_offset = (int64_t)guest_swaps - (int64_t)g_swap_count;
    }
    render::ss_reset();  // the renderer forgets surface contents and shader memos (Vulkan)
    g_dl_index.clear();  // lists recorded before the load say nothing about the loaded ones
    set_active_snapshot(nullptr);
}
