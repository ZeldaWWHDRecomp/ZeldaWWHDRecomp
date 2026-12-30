#include "gamepad_backdrop.h"
#include "metal_gamepad_backdrop.h"
#include "metal_draw_replay.h"
#include "metal_backdrop_source.h"
#include <optional>
#include "background_shaders.h"
#include "aspect.h"
#include "aspect_panes.h"
#include "tall_gamepad.h"
#include "renderer.h"
#include <chrono>
extern "C" uint64_t g_shader_state_gen;  // gx2_core.cpp: bumped by shader-relevant register changes
// Draw calls: shader translation (via the vendored decompiler), pipelines,
// resource binding and primitive submission. Binding conventions follow the
// MSL the decompiler emits (as used by Cemu's Metal renderer).
#include "Cafe/HW/Latte/Core/FetchShader.h"
#include "gfx/area_sample.h"
#include "gfx/sharp_text.h"
#include "gfx/msl_depth_output.h"
#include "gfx/sampler_lod_bias.h"
#include "gfx/shader_linkage.h"
#include "render_objects.h"
#include "pipeline_groups.h"
#include "gfx/shader_identity.h"
#include "gfx/target_draw_history.h"
#include "Cafe/HW/Latte/Core/LatteCachedFBO.h"
#include "Cafe/HW/Latte/Core/LatteShader.h"
#include "Cafe/HW/Latte/ISA/LatteReg.h"
#include "Cafe/HW/Latte/ISA/RegDefines.h"
#include "Cafe/HW/Latte/LegacyShaderDecompiler/LatteDecompiler.h"
#include "Cafe/HW/Latte/Renderer/Metal/LatteToMtl.h"
#include "gx2/gx2.h"
#include "render_prof.h"
#include "gx2/gx2_cmd.h"
#include "write_watch.h"
#include "metal.h"
#include "metal_memo.h"
#include "metal_cache_file.h"
#include "metal_recipe_keys.h"
#include "gfx/artistic_mips.h"
#include "cloud_proto.h"
#include "runtime.h"
#include "util/helpers/StringBuf.h"
#include <compression.h>

#include <condition_variable>
#include <mutex>
#include <thread>
#include <set>
#include <cstdarg>
#include <ctime>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

LatteDecompilerShader* FinishDecompiledShader(LatteDecompilerOutput_t& decompilerOutput);
Latte::E_GX2SURFFMT LatteTexture_ReconstructGX2Format(const Latte::LATTE_SQ_TEX_RESOURCE_WORD1_N& texUnitWord1,
                                                      const Latte::LATTE_SQ_TEX_RESOURCE_WORD4_N& texUnitWord4);
LatteFetchShader* LatteShaderRecompiler_createFetchShader(LatteFetchShader::CacheHash fsHash, uint32* contextRegister,
                                                           uint32* fsProgramCode, uint32 fsProgramSize);

using namespace Latte;

namespace gfx {
static float bitsf_(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }

// debug: WWHD_LOG_FRAME=n or n-m logs every draw of those frames
static uint64_t g_log_frame = ~0ull, g_log_frame_end = 0;
static bool g_log_init = [] {
    if (const char* e = getenv("WWHD_LOG_FRAME")) {
        g_log_frame = strtoull(e, (char**)&e, 10);
        g_log_frame_end = *e == '-' ? strtoull(e + 1, nullptr, 10) : g_log_frame;
    }
    return true;
}();
// F12 capture: the next frame's draw log goes to captures/<time>/draws.log and every
// full-screen pass (post-processing / deferred lighting) has its target dumped there
static std::atomic<bool> g_capture_requested{false};
static uint64_t g_capture_frame = ~0ull;
static std::string g_capture_dir;
static FILE* g_capture_log = nullptr;
void request_capture() { g_capture_requested = true; }
static bool capturing() { return R.frame == g_capture_frame; }
bool log_this_frame() { return capturing() || (R.frame >= g_log_frame && R.frame <= g_log_frame_end); }
static void dlog(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void dlog(const char* fmt, ...) {
    char line[4096];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (capturing() && g_capture_log) fprintf(g_capture_log, "%s\n", line);
    else LOG("%s", line);
}
#define DLOG(...) do { if (log_this_frame()) dlog(__VA_ARGS__); } while (0)

// called from swap() after R.frame advanced; returns the capture directory when this frame is captured
const char* capture_begin_frame() {
    if (g_capture_log) { fclose(g_capture_log); g_capture_log = nullptr; }
    static uint64_t envFrame = getenv("WWHD_CAPTURE") ? strtoull(getenv("WWHD_CAPTURE"), nullptr, 10) : ~0ull;  // scripted F12
    if (!g_capture_requested.exchange(false) && R.frame != envFrame) return nullptr;
    char dir[64];
    time_t t = time(nullptr);
    strftime(dir, sizeof dir, "captures/%Y%m%d-%H%M%S", localtime(&t));
    mkdir("captures", 0755);
    mkdir(dir, 0755);
    g_capture_dir = dir;
    g_capture_frame = R.frame;
    g_capture_log = fopen((g_capture_dir + "/draws.log").c_str(), "w");
    LOG("[gfx] capturing frame %llu to %s", (unsigned long long)R.frame, dir);
    return g_capture_dir.c_str();
}

// fast 64-bit hash over 8-byte words (shared with the Vulkan setup preparation: metal_recipe_keys.h)
static uint64_t hash_bytes(const void* data, size_t n, uint64_t h = 0x9E3779B97F4A7C15ull) {
    return gfx::mtlkey::hash_bytes(data, n, h);
}

// Per-draw memo switches; WWHD_MTL_CPU_MEMO=0 disables all (metal_memo.h).
static const bool g_memo_fetch = mtlmemo::memo_on("WWHD_MTL_MEMO_FETCH");
static const bool g_memo_sampler = mtlmemo::memo_on("WWHD_MTL_MEMO_SAMPLER");
static const bool g_memo_view = mtlmemo::memo_on("WWHD_MTL_MEMO_VIEW");
static const bool g_memo_pipeline = mtlmemo::memo_on("WWHD_MTL_MEMO_PIPELINE");
static const bool g_memo_reserve = mtlmemo::memo_on("WWHD_MTL_MEMO_RESERVE");
// shader programs rarely change in place: cache their hash per address, revalidated once per frame
struct ProgramHash {
    uint32_t size = 0;
    uint64_t hash = 0, frame = ~0ull;
};
static mtlmemo::ProgramHashMemo g_program_hash_cache;
static uint64_t program_hash(uint32_t addr, uint32_t size) {
    if (g_memo_fetch)
        return g_program_hash_cache.get(addr, size, R.frame,
                                        [](uint32_t a, uint32_t s) { return hash_bytes(mem::ptr(a), s); });
    static std::unordered_map<uint32_t, ProgramHash> map;
    auto& e = map[addr];
    if (e.size != size || e.frame != R.frame) {
        e.size = size; e.hash = hash_bytes(mem::ptr(addr), size); e.frame = R.frame;
    }
    return e.hash;
}
static uint64_t hash_regs(const uint32_t* regs, uint32_t first, uint32_t count, uint64_t h) {
    return hash_bytes(&regs[first], count * 4, h);
}

// ---------------------------------------------------------------- upload pool
// Transient per-draw data (indices, large support buffers) comes from shared
// buffers recycled once the GPU is done with them; buf borrows a pool buffer until pool_retire.
struct Upload {
    __unsafe_unretained id<MTLBuffer> buf;
    uint32_t offset;
};
static std::mutex g_pool_mutex;
static std::vector<id<MTLBuffer>> g_pool_free;
static std::vector<id<MTLBuffer>> g_pool_used;
static id<MTLBuffer> g_pool_cur = nil;
// bumped whenever the current chunk changes: a recycled chunk can come back as the same object, so
// "still the current chunk" is a generation, not a pointer comparison
static uint64_t g_pool_gen = 0;
static uint32_t g_pool_pos = 0;
constexpr uint32_t kPoolChunk = 8 << 20;

// room for size bytes (a multiple of 256) in the current chunk, starting a new one when it is full
static Upload reserve(uint32_t size) {
    if (!g_pool_cur || g_pool_pos + size > g_pool_cur.length) {
        std::lock_guard<std::mutex> lk(g_pool_mutex);
        if (g_pool_cur) g_pool_used.push_back(g_pool_cur);
        uint32_t want = std::max(kPoolChunk, size);
        g_pool_cur = nil;
        for (size_t i = 0; i < g_pool_free.size(); i++)
            if (g_pool_free[i].length >= want) {
                g_pool_cur = g_pool_free[i];
                g_pool_free.erase(g_pool_free.begin() + i);
                break;
            }
        if (!g_pool_cur) g_pool_cur = [R.device newBufferWithLength:want options:MTLResourceStorageModeShared];
        ++g_pool_gen;
        g_pool_pos = 0;
    }
    Upload u{g_pool_cur, g_pool_pos};
    g_pool_pos += size;
    return u;
}

static Upload upload(const void* data, uint32_t size) {
    size = (size + 255) & ~255u;
    Upload u = reserve(size);
    memcpy((uint8_t*)u.buf.contents + u.offset, data, size);
    rprof::add_upload(size);
    return u;
}

// Texture staging (WWHD_MTL_TEXTURE_STAGING): "pool" copies each level through the upload pool (recycled
// when the command buffer completes) while the command buffer's texture staging stays within
// WWHD_MTL_TEXTURE_STAGING_MB (default 16) and the level fits a pool chunk; anything else, and "buffer" (the
// default), gets its own buffer (newBufferWithBytes). Idea after aurora's per-frame staging (MIT;
// lib/gfx/texture.cpp); no code taken.
static size_t g_texture_staging_bytes;  // in the recording command buffer (pool_retire resets it)
uint64_t g_stat_staging_pool, g_stat_staging_pool_bytes, g_stat_staging_buffers, g_stat_staging_buffer_bytes;
bool texture_staging(const void* data, size_t size, id<MTLBuffer>* buf, NSUInteger* offset) {
    static const bool pool = [] {
        const char* e = getenv("WWHD_MTL_TEXTURE_STAGING");
        if (e && *e) LOG("[gfx] texture staging: %s (WWHD_MTL_TEXTURE_STAGING=%s)", strcmp(e, "pool") ? "own buffers" : "upload pool", e);
        return e && !strcmp(e, "pool");
    }();
    static const size_t budget = [] {
        const char* e = getenv("WWHD_MTL_TEXTURE_STAGING_MB");
        return size_t(e && *e ? std::max(0, atoi(e)) : 16) << 20;
    }();
    if (!pool || !size || size > kPoolChunk || g_texture_staging_bytes + size > budget) {
        ++g_stat_staging_buffers;
        g_stat_staging_buffer_bytes += size;
        return false;
    }
    Upload u = reserve(uint32_t((size + 255) & ~size_t(255)));
    memcpy((uint8_t*)u.buf.contents + u.offset, data, size);
    rprof::add_upload(rprof::kUpTexture, size);
    g_texture_staging_bytes += size;
    ++g_stat_staging_pool;
    g_stat_staging_pool_bytes += size;
    *buf = u.buf;
    *offset = u.offset;
    return true;
}

// Submitted uniform blocks (gx2/submitted_uniforms.h): uploaded once per submission and reused by
// the draws of the call while the upload chunk they are in is still the current one (a retired
// chunk is recycled when its command buffer completes)
static Upload submitted_upload(uint32_t addr, uint32_t size, const uint8_t* bytes) {
    struct Item { uint32_t size; Upload u; };
    static std::unordered_map<uint32_t, Item> items;
    static uint64_t itemsFor = 0;
    static uint64_t itemsChunk = ~0ull;  // g_pool_gen of the chunk the items are in
    if (itemsFor != gx2::submitted_uniforms_id() || itemsChunk != g_pool_gen) {
        items.clear();
        itemsFor = gx2::submitted_uniforms_id();
    }
    auto it = items.find(addr);
    if (it != items.end() && it->second.size == size) return it->second.u;
    Upload u = upload(bytes, size);
    if (itemsChunk != g_pool_gen) {  // the upload began a new chunk: the earlier items are in a retired one
        items.clear();
        itemsChunk = g_pool_gen;
    }
    items[addr] = {size, u};
    return u;
}

// Vertex buffers and uniform blocks the CPU rewrites. Metal binds them straight from guest memory,
// and the GPU reads them when it runs, after the render thread recorded the draw; by then the game may
// already have written the next frame's data into a dynamic buffer, so what a draw showed depended on
// GPU timing (pictures differed from run to run). A range is bound from guest memory while the CPU
// never writes it after its first use (static meshes: no copy); once a write to it is seen
// (write_watch.h), it is copied at record time like Vulkan does, and that copy is reused by later
// draws while the range is unchanged and its upload chunk is current. Without write tracking: as
// before. (Uniform blocks of display lists use their submitted bytes, gx2/submitted_uniforms.h.)
// WWHD_METAL_VB_COPY=0 / WWHD_METAL_UBO_COPY=0 bind those from guest memory again (comparisons).
enum GuestRangeKind { kRangeVertex, kRangeUniform, kRangeIndex, kRangeKinds };
struct GuestRange {
    uint64_t stamp = 0;          // write stamp when armed (static) or when copied (dynamic)
    uint64_t checkedFrame = ~0ull, seq = 0;
    bool dynamic = false;
    Upload copy{nil, 0};
    uint64_t copyGen = ~0ull;    // g_pool_gen of the chunk holding the copy
};
static std::unordered_map<uint64_t, GuestRange> g_guest_ranges[kRangeKinds];
static uint64_t g_range_copy_bytes[kRangeKinds], g_range_copies[kRangeKinds];
static bool rewritten_copy(GuestRangeKind kind, uint32_t addr, uint32_t size, Upload& out, bool snapshotNow = false) {
    static const bool off[kRangeKinds] = {
        getenv("WWHD_METAL_VB_COPY") && !atoi(getenv("WWHD_METAL_VB_COPY")),
        getenv("WWHD_METAL_UBO_COPY") && !atoi(getenv("WWHD_METAL_UBO_COPY")),
        false};
    if (off[kind] || !wwatch::active() || !size) return false;
    GuestRange& r = g_guest_ranges[kind][(uint64_t)addr << 32 | size];
    if (!r.dynamic) {
        if (r.checkedFrame == ~0ull) {
            r.stamp = wwatch::arm(addr, size);
            r.checkedFrame = R.frame;
            if (!snapshotNow) return false;
        } else {
            if (r.checkedFrame == R.frame) return false;  // checked this frame
            r.checkedFrame = R.frame;
            if (!wwatch::written_since(addr, size, r.stamp)) return false;
        }
        r.dynamic = true;
        r.copy = Upload{nil, 0};
    }
    const uint64_t seq = wwatch::write_seq();
    if (r.copy.buf && r.copyGen == g_pool_gen && (r.seq == seq || !wwatch::written_since(addr, size, r.stamp))) {
        r.seq = seq;
        out = r.copy;
        return true;
    }
    r.stamp = wwatch::arm(addr, size);  // arm before reading (write_watch.h)
    r.seq = wwatch::write_seq();
    out = r.copy = upload(mem::ptr(addr), size);
    r.copyGen = g_pool_gen;
    g_range_copy_bytes[kind] += size;
    ++g_range_copies[kind];
    return true;
}

// called before a command buffer commits: buffers used so far are recycled when it completes
void pool_retire(id<MTLCommandBuffer> cmd) {
    g_texture_staging_bytes = 0;
    // the GPU timeline of the performance report (render_prof.h add_gpu_span): this command buffer's GPU interval
    if (rprof::enabled())
        [cmd addCompletedHandler:^(id<MTLCommandBuffer> done) {
            if (done.GPUEndTime > done.GPUStartTime && done.GPUStartTime > 0)
                rprof::add_gpu_span(done.GPUStartTime * 1e9, done.GPUEndTime * 1e9);
        }];
    std::vector<id<MTLBuffer>> used;
    {
        std::lock_guard<std::mutex> lk(g_pool_mutex);
        if (g_pool_cur) {
            g_pool_used.push_back(g_pool_cur);
            g_pool_cur = nil;
            ++g_pool_gen;
        }
        used.swap(g_pool_used);
    }
    if (used.empty()) return;
    __block std::vector<id<MTLBuffer>> blockUsed = std::move(used);
    [cmd addCompletedHandler:^(id<MTLCommandBuffer>) {
        std::lock_guard<std::mutex> lk(g_pool_mutex);
        for (auto& b : blockUsed) g_pool_free.push_back(b);
    }];
}

// ---------------------------------------------------------------- fetch shaders
struct FetchShaderEntry {
    LatteFetchShader* fs;
};
static std::unordered_map<uint64_t, LatteFetchShader*> g_fetch;

struct FetchLast {
    bool valid = false;
    uint32_t prog = 0, fmt = 0;  // fmt: 1 = WWFA table, 2 = fetch program
    uint64_t base = 0, key = 0;
    uint32_t strides[16] = {};
    LatteFetchShader* fs = nullptr;
    LatteFetchShader* hit(uint32_t p, uint32_t f, uint64_t b, const uint32_t* regs, uint64_t* keyOut) const {
        if (!g_memo_fetch || !valid || prog != p || fmt != f || base != b) return nullptr;
        for (uint32_t i = 0; i < 16; i++)
            if (((regs[mmSQ_VTX_ATTRIBUTE_BLOCK_START + i * 7 + 2] >> 11) & 0xFFFF) != strides[i]) return nullptr;
        *keyOut = key;
        return fs;
    }
    void save(uint32_t p, uint32_t f, uint64_t b, const uint32_t* regs, uint64_t k, LatteFetchShader* shader) {
        valid = true; prog = p; fmt = f; base = b; key = k; fs = shader;
        for (uint32_t i = 0; i < 16; i++) strides[i] = (regs[mmSQ_VTX_ATTRIBUTE_BLOCK_START + i * 7 + 2] >> 11) & 0xFFFF;
    }
};
static FetchLast g_fetch_last;
static LatteFetchShader* get_fetch_shader(const uint32_t* regs, uint64_t* keyOut) {
    uint32_t prog = regs[mmSQ_PGM_START_FS] << 8;
    if (!prog) return nullptr;
    if (uint64_t(prog) + 32 <= 0x100000000ull && !memcmp(mem::ptr(prog), "WWFA0001", 8)) {
        const uint8_t* p = mem::ptr(prog);
        auto word = [](const uint8_t* q) { return uint32_t(q[0]) | uint32_t(q[1]) << 8 |
            uint32_t(q[2]) << 16 | uint32_t(q[3]) << 24; };
        const uint32_t count = word(p + 16);
        if (count > 64) return nullptr;
        const uint64_t base = uint64_t(word(p + 24)) | uint64_t(word(p + 28)) << 32;
        if (auto* hit = g_fetch_last.hit(prog, 1, base, regs, keyOut)) return hit;
        const uint64_t h = gfx::mtlkey::mix_strides(regs, base);
        *keyOut = h;
        if (auto it = g_fetch.find(h); it != g_fetch.end()) {
            g_fetch_last.save(prog, 1, base, regs, h, it->second);
            return it->second;
        }
        auto* fs = gx2::decode_fetch_attributes(prog, 32 + count * 52, nullptr);
        if (fs) {
            fs->CheckIfVerticesNeedManualFetchMtl(const_cast<uint32_t*>(regs));
            g_fetch.emplace(h, fs);
            g_fetch_last.save(prog, 1, base, regs, h, fs);
        }
        return fs;
    }
    // either our compact encoding (from GX2InitFetchShaderEx) or real fetch shader microcode shipped with the game
    bool ours = ld32(prog) == 0x57574653;
    uint32_t size = ours ? 16 + ld32(prog + 4) * 16 : regs[mmSQ_PGM_START_FS + 1] << 3;
    if (size > 0x1000) return nullptr;
    // strides decide between vertex-descriptor fetch and manual fetch in the shader
    const uint64_t base = program_hash(prog, size);
    if (auto* hit = g_fetch_last.hit(prog, 2, base, regs, keyOut)) return hit;
    const uint64_t h = gfx::mtlkey::mix_strides(regs, base);
    *keyOut = h;
    auto it = g_fetch.find(h);
    if (it != g_fetch.end()) {
        g_fetch_last.save(prog, 2, base, regs, h, it->second);
        return it->second;
    }
    LatteFetchShader* fs = ours ? gx2::build_fetch_shader(prog)
                                : LatteShaderRecompiler_createFetchShader(h, (uint32*)regs, (uint32*)mem::ptr(prog), size);
    if (fs && ours) {
        for (auto& g : fs->bufferGroups) {
            uint32_t stride = (regs[mmSQ_VTX_ATTRIBUTE_BLOCK_START + g.attributeBufferIndex * 7 + 2] >> 11) & 0xFFFF;
            if (stride % 4) fs->mtlFetchVertexManually = true;
            for (sint32 i = 0; i < g.attribCount; i++)
                if (g.attrib[i].offset + GetMtlVertexFormatSize(g.attrib[i].format) > stride) fs->mtlFetchVertexManually = true;
        }
    }
    g_fetch[h] = fs;
    g_fetch_last.save(prog, 2, base, regs, h, fs);
    return fs;
}

// ---------------------------------------------------------------- shaders
// Shaders and pipelines compile in the background (WWHD_SYNC_SHADERS=1 waits instead); draws that
// need one still compiling are skipped for those frames rather than stalling the game.
static const bool g_sync_shaders = getenv("WWHD_SYNC_SHADERS") != nullptr;
enum CompileState { CS_PENDING, CS_READY, CS_FAILED, CS_DEFERRED };  // deferred: translated from the cache, not compiled yet

// Metal's completion handlers publish results through compile_done, which wakes the render thread
// if it's blocked in wait_compiled
static std::mutex g_compile_mu;
static std::condition_variable g_compile_cv;
static void compile_done(std::atomic<int>& st, int v) {
    {
        std::lock_guard<std::mutex> lk(g_compile_mu);
        st.store(v, std::memory_order_release);
    }
    g_compile_cv.notify_all();
}

struct Shader {
    uint64_t key = 0;
    gfx::ProgramKind kind = gfx::ProgramKind::Other;
    uint32_t gatherUnits = 0;                 // pixel: the units it gathers from (area_sample::gathered_units)
    LatteDecompilerShader* dec = nullptr;
    id<MTLFunction> fn = nil;                 // valid once state == CS_READY
    std::atomic<int> state{CS_PENDING};
    int attempts = 0;                         // Metal compiles started (render thread)
    uint64_t retryFrame = 0;                  // a failed compile is retried from this frame on (0: not scheduled)
    std::vector<uint8_t> packed;              // a deferred compile's MSL, LZ4 (pack_source); empty: none
    uint32_t packedLen = 0;                   // its length unpacked
    // pixel shaders that write depth: the same program without its depth output, for pipelines without a
    // depth attachment (gfx/msl_depth_output.h, get_pipeline); compiled on first use. Same key (recipes
    // name the shader), own copy of the translation's metadata (depthMask off) and source.
    Shader* noDepth = nullptr;
};

// A Metal compile or pipeline build can fail for reasons that have nothing to do with the source:
// the compiler service (MTLCompilerService) being interrupted or out of memory, which is more likely
// during the startup burst of cache replay and background builds. A failure used to be final for
// the whole session, so one unlucky compile could drop a pass for good (issue #47: the ambient
// occlusion pass missing left every shadowed area black until the next launch). Failed compiles are
// retried a few times on later frames (backoff kRetryFrames * attempts); translation errors (no
// MSL at all) still fail at once.
// test aid: WWHD_TEST_FAIL_COMPILES=n fails the first n attempts of every shader and pipeline compile
constexpr int kCompileAttempts = 4;
constexpr uint64_t kRetryFrames = 30;
static const int g_test_fail_compiles = getenv("WWHD_TEST_FAIL_COMPILES") ? atoi(getenv("WWHD_TEST_FAIL_COMPILES")) : 0;

// render thread: true when a failed compile with attempts left is due for its retry (schedules the
// retry on the first call after the failure)
// (now: retry at once, for a draw that must not be skipped; see wait_compiled)
template <class T>
static bool retry_due(T* x, bool now = false) {
    if (x->attempts >= kCompileAttempts) return false;
    if (now) { x->retryFrame = 0; return true; }
    if (!x->retryFrame) {
        x->retryFrame = R.frame + kRetryFrames * (uint64_t)x->attempts;
        return false;
    }
    if (R.frame < x->retryFrame) return false;
    x->retryFrame = 0;
    return true;
}
static std::unordered_map<uint64_t, Shader*> g_shaders;
// Metal compiles (shaders and pipelines) started and not finished yet; background work holds back while it's high
static std::atomic<int> g_compiles_in_flight{0};
// time spent per stage, reported with the skip statistics
static double g_t_decompile, g_t_msl, g_t_pipeline;
static double now_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

static void report_compile_error(const char* src, uint64_t key, NSError* err, int attempt, bool libraryBuilt) {
    const char* why = libraryBuilt ? "entry point missing" : err ? err.localizedDescription.UTF8String : "no error given";
    LOG("[gfx] shader %016llx failed to compile (attempt %d of %d%s): %s", (unsigned long long)key, attempt, kCompileAttempts,
        attempt < kCompileAttempts ? ", will retry" : "", why ? why : "?");
    static std::atomic<int> dumped{0};
    if (dumped++ < 3) {
        FILE* f = fopen([NSString stringWithFormat:@"failed_shader_%016llx.metal", (unsigned long long)key].UTF8String, "w");
        if (f) { fputs(src, f); fclose(f); }
    }
}

// Latte addresses texels in fixed point (1/256 texel); Apple GPUs use full float precision. A point
// sample placed exactly on a texel boundary (e.g. the game's 2:1 depth downsample) then picks a
// neighbour depending on interpolation noise, which shows up as streaks in ambient occlusion.
// Snapping 2D float-texture coordinates to the 1/256 grid makes those picks consistent again.
static std::string snap_texcoords(const char* src) {
    static const bool off = getenv("WWHD_NO_UV_SNAP") != nullptr;
    std::string s = src;
    if (off) return s;
    // one pass each over the declarations and the sample calls (this runs on the render thread for
    // every compile); the output is byte-identical to wrapping each texture slot in turn, which keeps
    // the system Metal cache (keyed by source) valid
    static const char kDecl[] = "texture2d<float> tex", kCall[] = ".sample(samplr";
    uint32_t is2d = 0;
    for (size_t p = s.find(kDecl); p != std::string::npos; p = s.find(kDecl, p + 1)) {
        char* end;
        long t = strtol(s.c_str() + p + strlen(kDecl), &end, 10);
        if (end != s.c_str() + p + strlen(kDecl) && t >= 0 && t < 32 && !strncmp(end, " [[", 3)) is2d |= 1u << t;
    }
    if (!is2d) return s;
    // insertion points in the original text: "wwhd_snap(texN, " before float2(, ")" after its close
    std::vector<std::pair<size_t, int>> ins;  // (position, slot), slot < 0: closing paren
    uint32_t broken = 0;
    for (size_t p = s.find(kCall); p != std::string::npos; p = s.find(kCall, p + 1)) {
        size_t d = p;
        while (d > 0 && isdigit((unsigned char)s[d - 1])) d--;
        if (d == p || d < 3 || s.compare(d - 3, 3, "tex")) continue;
        int t = atoi(s.c_str() + d);
        if (t >= 32 || !(is2d >> t & 1) || (broken >> t & 1)) continue;
        char call[32];
        int n = snprintf(call, sizeof call, "%d.sample(samplr%d, float2(", t, t);
        if (s.compare(d, n, call)) continue;
        size_t arg = d + n - 7, e = arg + 6;
        for (int depth = 0; e < s.size(); e++) {
            if (s[e] == '(') depth++;
            else if (s[e] == ')' && --depth == 0) break;
        }
        if (e >= s.size()) { broken |= 1u << t; continue; }
        ins.push_back({arg, t});
        ins.push_back({e + 1, -1});
    }
    if (ins.empty()) return s;
    std::stable_sort(ins.begin(), ins.end(), [](auto& x, auto& y) { return x.first < y.first || (x.first == y.first && x.second < y.second); });
    std::string out =
        "#include <metal_stdlib>\nusing namespace metal;\n"
        "static inline float2 wwhd_snap(texture2d<float> t, float2 uv) {\n"
        "    float2 sz = float2(t.get_width(), t.get_height()) * 256.0;\n"
        "    return rint(uv * sz) / sz;\n}\n";
    out.reserve(out.size() + s.size() + ins.size() * 16);
    size_t at = 0;
    for (auto& [pos, t] : ins) {
        out.append(s, at, pos - at);
        at = pos;
        if (t < 0) out += ')';
        else out += "wwhd_snap(tex" + std::to_string(t) + ", ";
    }
    out.append(s, at, std::string::npos);
    return out;
}

// A shader's MSL (dec->strBuf_shaderSource, 5-25 KB) is the only copy of its translation: it stays while a
// compile may still need it (a deferred compile, a retry after a failure, WWHD_MTL_SHADER_KEY_VERIFY's
// comparisons) and goes once the compile succeeded. The cache replay translates every known shader at
// startup and compiles them a few per frame afterwards: their texts waiting meanwhile (over 100 MB) left
// holes all over the heap that it could not hand back once freed, so a deferred compile's text waits
// LZ4-packed (pack_source; shader text packs several times smaller) and is unpacked for the compile.
// Completion handlers queue a compiled shader; the render thread frees its source
// (release_compiled_sources, from cache_warm_step), as only it reads the source.
static bool key_verify();
static std::mutex g_compiled_mu;
static std::vector<Shader*> g_compiled;  // g_compiled_mu
static void release_source(Shader* s) {
    if (!s->dec || key_verify()) return;
    delete s->dec->strBuf_shaderSource;
    s->dec->strBuf_shaderSource = nullptr;
    std::vector<uint8_t>().swap(s->packed);
}
static void pack_source(Shader* s) {
    if (!s->dec || !s->dec->strBuf_shaderSource || key_verify()) return;
    const char* src = s->dec->strBuf_shaderSource->c_str();
    const size_t n = strlen(src);
    static std::vector<uint8_t> scratch;  // render thread
    scratch.resize(n + 64);
    const size_t m = compression_encode_buffer(scratch.data(), scratch.size(), (const uint8_t*)src, n, nullptr, COMPRESSION_LZ4);
    if (!m || m >= n) return;  // kept as text
    s->packed.assign(scratch.begin(), scratch.begin() + m);
    s->packedLen = uint32_t(n);
    delete s->dec->strBuf_shaderSource;
    s->dec->strBuf_shaderSource = nullptr;
}
// the MSL to compile: the text, or the packed text unpacked ("" if neither is there)
static std::string shader_source(const Shader* s) {
    if (s->dec && s->dec->strBuf_shaderSource) return s->dec->strBuf_shaderSource->c_str();
    if (s->packed.empty()) return {};
    std::string t(s->packedLen, '\0');
    if (compression_decode_buffer((uint8_t*)t.data(), t.size(), s->packed.data(), s->packed.size(), nullptr, COMPRESSION_LZ4) != t.size())
        return {};
    return t;
}
static void release_compiled_sources() {
    std::vector<Shader*> done;
    {
        std::lock_guard<std::mutex> lk(g_compiled_mu);
        done.swap(g_compiled);
    }
    for (Shader* s : done)
        if (s->state.load(std::memory_order_acquire) == CS_READY) release_source(s);
}

// ---------------------------------------------------------------- packaged shader library
// Every shader a launch replays, compiled once by setup, so the game compiles none and keeps no shader text.
// Each function is named after a hash of the exact MSL it was built from (library_name): not the shader's key,
// which depends on the order records are replayed in, while equal sources are one function. A shader whose
// source differs (another setting, a mod, a game update) finds nothing and compiles as before.
// Setup makes it with Xcode 26 or newer (its Metal compiler), as shaders.metallib next to the generation's
// headstart.bin: the Metal warm (--warm-shaders) with WWHD_SHADERLIB_SOURCES=<folder> writes every shader's
// source, and tools/installer/shader_library.py compiles them into one library. Without it the game compiles
// its shaders as before.
// WWHD_SHADERLIB=<path> overrides the location (else next to WWHD_HEADSTART, then the app's resources);
// WWHD_SHADERLIB=0: none.
static NSDictionary<NSString*, id<MTLLibrary>>* g_shaderlibs = nil;  // function name -> its library
static size_t g_shaderlib_hits = 0, g_shaderlib_misses = 0;
static const char* g_shaderlib_sources = [] { const char* e = getenv("WWHD_SHADERLIB_SOURCES"); return e && *e ? e : nullptr; }();
static size_t g_shaderlib_sources_written = 0;

static std::string library_name(const std::string& msl) {
    char name[24];
    snprintf(name, sizeof name, "w%016llx", (unsigned long long)hash_bytes(msl.data(), msl.size()));
    return name;
}

static void shaderlib_load() {
    if (g_shaderlib_sources) return;  // every shader written, none taken from an older library
    const char* env = getenv("WWHD_SHADERLIB");
    if (env && !strcmp(env, "0")) return;
    NSFileManager* fm = [NSFileManager defaultManager];
    NSString* path = env && *env ? [NSString stringWithUTF8String:env] : nil;
    if (!path) {
        if (const char* headstart = getenv("WWHD_HEADSTART"); headstart && *headstart && strcmp(headstart, "0")) {
            NSString* next = [[[NSString stringWithUTF8String:headstart] stringByDeletingLastPathComponent]
                stringByAppendingPathComponent:@"shaders.metallib"];
            if ([fm fileExistsAtPath:next]) path = next;
        }
    }
    if (!path) path = [[NSBundle mainBundle] pathForResource:@"shaders" ofType:@"metallib"];
    if (!path || ![fm fileExistsAtPath:path]) {
        if (env && *env) LOG("[gfx] shader library %s: not found", env);
        return;
    }
    // the library now (milliseconds); each function's name finds it
    NSError* err = nil;
    id<MTLLibrary> lib = [R.device newLibraryWithURL:[NSURL fileURLWithPath:path] error:&err];
    if (!lib) {
        LOG("[gfx] shader library %s: %s", path.UTF8String, err.localizedDescription.UTF8String ?: "failed");
        return;
    }
    NSMutableDictionary<NSString*, id<MTLLibrary>>* names = [NSMutableDictionary dictionary];
    for (NSString* name in lib.functionNames) names[name] = lib;
    if (!names.count) return;
    g_shaderlibs = names;
    LOG("[gfx] shader library %s: %zu functions", path.UTF8String, (size_t)names.count);
}

// a translated shader from the library (true: ready, its text gone)
static bool shaderlib_take(Shader* s) {
    if ((!g_shaderlibs && !g_shaderlib_sources) || !s->dec || !s->dec->strBuf_shaderSource) return false;
    const std::string msl = snap_texcoords(s->dec->strBuf_shaderSource->c_str());
    const std::string lname = library_name(msl);
    if (g_shaderlib_sources) {
        // the source as shader_library.py compiles it: compile_msl's own with the entry point renamed (the
        // same source again, from another key, is already there: one function)
        static const bool made = (mkdir(g_shaderlib_sources, 0755), true);
        (void)made;
        const std::string path = std::string(g_shaderlib_sources) + "/" + lname + ".metal";
        struct stat st;
        if (stat(path.c_str(), &st) != 0)
            if (FILE* f = fopen(path.c_str(), "w")) {
                std::string out = msl;
                if (const size_t at = out.find(" main0("); at != std::string::npos) out.replace(at + 1, 5, lname);
                fwrite(out.data(), 1, out.size(), f);
                fclose(f);
                g_shaderlib_sources_written++;
            }
        return false;
    }
    NSString* name = [NSString stringWithUTF8String:lname.c_str()];
    id<MTLFunction> fn = [g_shaderlibs[name] newFunctionWithName:name];
    if (!fn) { g_shaderlib_misses++; return false; }
    g_shaderlib_hits++;
    s->fn = fn;
    s->state = CS_READY;
    release_source(s);
    return true;
}

static void compile_msl(Shader* sh, const char* rawSrc, uint64_t key) {
    const int attempt = ++sh->attempts;
    const bool injectFailure = attempt <= g_test_fail_compiles;
    MTLCompileOptions* opt = [MTLCompileOptions new];
    if (@available(macOS 15.0, *)) {
        opt.mathMode = MTLMathModeSafe;
    } else {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        opt.fastMathEnabled = NO;  // the pre-15 spelling of MTLMathModeSafe
#pragma clang diagnostic pop
    }
    opt.languageVersion = MTLLanguageVersion3_0;
    std::string snapped = snap_texcoords(rawSrc);
    const char* src = snapped.c_str();
    NSString* source = [NSString stringWithUTF8String:src];
    // test aid: WWHD_MSL_NONCE=<text> changes every source so the system Metal cache misses (fresh install).
    // The entry point is renamed too: the GPU-code cache behind pipeline creation is keyed by the compiled
    // function, which a comment doesn't change.
    NSString* entry = @"main0";
    if (const char* nonce = getenv("WWHD_MSL_NONCE")) {
        std::string name = "main0_";
        for (const char* c = nonce; *c; c++) name += isalnum((unsigned char)*c) ? *c : '_';
        entry = [NSString stringWithUTF8String:name.c_str()];
        source = [[NSString stringWithFormat:@"// %s\n%@", nonce, source]
            stringByReplacingOccurrencesOfString:@" main0(" withString:[NSString stringWithFormat:@" %@(", entry]];
    }
    if (g_sync_shaders) {
        NSError* err = nil;
        id<MTLLibrary> lib = injectFailure ? nil : [R.device newLibraryWithSource:source options:opt error:&err];
        id<MTLFunction> fn = lib ? [lib newFunctionWithName:entry] : nil;
        if (!fn) { report_compile_error(src, key, err, attempt, lib != nil); sh->state = CS_FAILED; return; }
        sh->fn = fn;
        sh->state = CS_READY;
        release_source(sh);
        return;
    }
    std::string copy = src;
    g_compiles_in_flight++;
    [R.device newLibraryWithSource:source options:opt completionHandler:^(id<MTLLibrary> lib, NSError* err) {
        if (injectFailure) lib = nil;
        id<MTLFunction> fn = lib ? [lib newFunctionWithName:entry] : nil;
        if (!fn) { report_compile_error(copy.c_str(), key, err, attempt, lib != nil); compile_done(sh->state, CS_FAILED); g_compiles_in_flight--; return; }
        sh->fn = fn;
        {
            std::lock_guard<std::mutex> lk(g_compiled_mu);
            g_compiled.push_back(sh);
        }
        compile_done(sh->state, CS_READY);
        g_compiles_in_flight--;
    }];
}

// registers that influence how a shader stage is translated (gathered, then hashed in one pass)
static uint64_t stage_state_hash(const uint32_t* regs, uint64_t h, uint32_t texBase) {
    // most lookups gather the same words as the previous one for this stage (the state generation
    // also moves for registers that don't end up here): gather into the spare buffer and compare
    // instead of rehashing. Render thread only.
    struct Last { uint64_t in = 0, out = 0; uint32_t n = 0, cur = 0; uint32_t buf[2][gfx::mtlkey::kStageWords]; };
    static Last last[2];
    Last& L = last[texBase == REGADDR::SQ_TEX_RESOURCE_WORD0_N_VS ? 0 : 1];
    uint32_t* buf = L.buf[L.cur ^ 1];
    const uint32_t n = gfx::mtlkey::stage_words(regs, texBase, buf);  // (metal_recipe_keys.h)
    if (L.n == n && L.in == h && !memcmp(L.buf[L.cur], buf, n * 4)) return L.out;
    L.cur ^= 1;
    L.in = h;
    L.n = n;
    return L.out = hash_bytes(buf, n * 4, h);
}

static Shader* get_shader_uncached(const uint32_t* regs, bool vertex, LatteFetchShader* fs, uint64_t fsKey);

static Shader* get_shader(const uint32_t* regs, bool vertex, LatteFetchShader* fs, uint64_t fsKey) {
    // nothing shader-relevant changed since the previous draw: same shader. The draw sets the
    // primitive type without a register write (no generation bump); vertex keys read it (points, rects)
    struct Last { uint64_t gen = 0, frame = ~0ull, fsKey = 0; uint32_t prim = 0; Shader* s = nullptr; };
    static Last last[2];
    Last& L = last[vertex ? 0 : 1];
    const uint32_t prim = vertex ? regs[REGADDR::VGT_PRIMITIVE_TYPE] & 0x3F : 0;
    if (L.gen == g_shader_state_gen && L.frame == R.frame && (!vertex || (L.fsKey == fsKey && L.prim == prim))) return L.s;
    Shader* s = get_shader_uncached(regs, vertex, fs, fsKey);
    L = Last{g_shader_state_gen, R.frame, fsKey, prim, s};
    return s;
}

static void cache_record_shader(const uint32_t* regs, bool vertex);
static bool g_defer_compiles = false;
static std::vector<Shader*> g_deferred_shaders;

static void compile_deferred(Shader* s) {
    if (s->state != CS_DEFERRED) return;
    s->state = CS_PENDING;
    const std::string src = shader_source(s);
    compile_msl(s, src.c_str(), s->key);
}

// render thread: start the retry of a failed Metal compile when it is due (see kCompileAttempts).
// Shaders that failed to translate (no dec) never compiled and are not retried.
static void retry_failed_compile(Shader* s, bool now = false) {
    if (!s || !s->dec || s->state.load(std::memory_order_acquire) != CS_FAILED || !retry_due(s, now)) return;
    LOG("[gfx] retrying shader %016llx compile (attempt %d of %d)", (unsigned long long)s->key, s->attempts + 1, kCompileAttempts);
    s->state = CS_PENDING;
    const std::string src = shader_source(s);
    compile_msl(s, src.c_str(), s->key);
}

// ---------------------------------------------------------------- shader keys
// Two levels, as the Vulkan renderer's (gfx/vulkan/shaders.cpp; docs/vulkan.md, "Shader keys"), plus
// what the MSL translation reads beyond the GLSL one:
// - linkage: the program, the fetch shader (its key has the vertex strides, which choose between
//   vertex-descriptor and manual fetch) and gfx::gather_shader_linkage; for vertex shaders also the
//   whole PS input table (VertexOut declares every PS input, written or not), whether rasterization
//   is enabled (LatteContextRegister::IsRasterizationEnabled) and rect emulation; for pixel shaders
//   whether the depth buffer is active (the analyzer drops a depth export without it).
// - variant: per used texture unit its dimension and integer format; for vertex shaders, per export
//   its semantic id and the PS input it lands in, and streamout strides when it writes streamout; for
//   pixel shaders, per colour output its target's data type (float4/int4/uint4 outputs) and, per used
//   unit, the colour target it reads through framebuffer fetch (found as the analyzer finds it) with
//   that target's data type. Units, exports and colour outputs come from the program's first
//   translation.
// Render-target formats of targets the shader doesn't write or read, samplers and units it doesn't
// sample are not in the key. Shader::key stays the wide key (stage_state_hash) of the state the shader
// was translated with: recipe files (the user cache, the head start and its template) name shaders by
// it, and replaying a record maps the wide key it names to the shared shader.
// WWHD_MTL_SHADER_KEY_VERIFY=1 translates again once per new wide key the narrow key gives an existing
// shader, and compares the MSL and the binding metadata ("[gfx shader key] VIOLATION").
struct ProgramUse {
    bool known = false;
    uint8_t unitCount = 0;
    std::array<uint8_t, LATTE_NUM_MAX_TEX_UNITS> units{};
    uint32_t exports = 0;
    bool streamout = false;
    const LatteDecompilerShader* dec = nullptr;  // the first translation: its colour outputs
    Shader* failed = nullptr;
};
namespace { extern bool g_cache_replaying; }  // persistent shader cache (below)
static std::unordered_map<uint64_t, ProgramUse> g_program_uses;  // linkage key -> use
static std::unordered_map<uint64_t, Shader*> g_variants;         // narrow key -> shader
static size_t g_translations = 0;
static uint64_t g_key_checks = 0, g_key_violations = 0;
static std::unordered_set<uint64_t> g_verified_wide;

static bool key_verify() {
    static const bool on = [] { const char* e = getenv("WWHD_MTL_SHADER_KEY_VERIFY"); return e && *e && strcmp(e, "0"); }();
    return on;
}

static uint64_t wide_key(const uint32_t* regs, bool vertex, uint64_t base, uint64_t fsKey) {
    uint64_t key = stage_state_hash(regs, base, vertex ? REGADDR::SQ_TEX_RESOURCE_WORD0_N_VS : REGADDR::SQ_TEX_RESOURCE_WORD0_N_PS);
    return vertex ? key ^ fsKey * 31 : key;
}

static uint64_t linkage_key(const uint32_t* regs, bool vertex, const LatteFetchShader* fs, uint64_t seed) {
    std::array<uint32_t, gfx::kShaderLinkageWords + 1 + GPU7_PS_MAX_INPUTS + 1> words;
    size_t n = gfx::gather_shader_linkage(regs, vertex, fs, false, words.data());
    const auto& lcr = *(const LatteContextRegister*)regs;
    if (vertex) {
        n += gfx::gather_ps_input_table(regs, words.data() + n);
        words[n++] = (lcr.IsRasterizationEnabled() ? 1u : 0u) | (UseRectEmulation(lcr) ? 2u : 0u);
    } else {
        words[n++] = LatteMRT::GetActiveDepthBufferMask(lcr) ? 1u : 0u;
    }
    return hash_bytes(words.data(), n * 4, seed);
}

// the colour target a pixel shader's texture unit reads through framebuffer fetch, 255 for none
// (LatteDecompilerAnalyzer.cpp, "check if textures are used as render targets")
static uint32_t fetched_target(const LatteContextRegister& lcr, const uint32_t* regs, uint8_t colorMask, uint32_t unit) {
    const auto& tex = lcr.SQ_TEX_START_PS[unit];
    const uint32_t physAddr = tex.word2.get_BASE_ADDRESS() << 8;
    if (!physAddr || tex.word0.get_DIM() != Latte::E_DIM::DIM_2D || tex.word5.get_LAST_LEVEL() != 0) return 255;
    const auto format = LatteTexture_ReconstructGX2Format(tex.word1, tex.word4);
    const uint32_t tileMode = (uint32_t)tex.word0.get_TILE_MODE();
    for (uint32_t i = 0; i < 8; i++) {
        if (!(colorMask & (1u << i))) continue;
        if ((regs[mmCB_COLOR0_BASE + i] & 0xFFFFFF00) == physAddr && LatteMRT::GetColorBufferFormat(i, lcr) == format &&
            ((regs[mmCB_COLOR0_INFO + i] >> 8) & 0xF) == tileMode)
            return i;
    }
    return 255;
}

static uint64_t variant_key(const uint32_t* regs, bool vertex, const ProgramUse& use, uint64_t linkage) {
    std::array<uint32_t, 2 * LATTE_NUM_MAX_TEX_UNITS + 32 + 4 + 1> words;
    size_t n = 0;
    const uint32_t base = vertex ? REGADDR::SQ_TEX_RESOURCE_WORD0_N_VS : REGADDR::SQ_TEX_RESOURCE_WORD0_N_PS;
    for (uint32_t i = 0; i < use.unitCount; ++i) {
        const uint32_t* w = regs + base + use.units[i] * 7;
        // dimension (sampler type) and NUM_FORMAT_ALL == INT (integer sampler); analyzer.cpp
        words[n++] = (w[0] & 7) | (((w[4] >> 8) & 3) == 1 ? 8u : 0u);
    }
    if (vertex) {
        // per exported parameter its semantic id and the PS input it lands in (location, flat,
        // noperspective), as _emitVSOutputs resolves it against the PS input table
        if (use.exports) {
            const uint32_t control0 = regs[mmSPI_PS_IN_CONTROL_0];
            const uint32_t inputs = std::min<uint32_t>(control0 & 0x3F, GPU7_PS_MAX_INPUTS);
            const uint32_t position = (control0 >> 8) & 1 ? (control0 >> 10) & 0x1F : 0xFFFFFFFFu;
            for (uint32_t i = 0; i < 32; ++i) {
                if (!(use.exports & (1u << i))) continue;
                const uint32_t semantic = (regs[mmSPI_VS_OUT_ID_0 + i / 4] >> (8 * (i % 4))) & 0xFF;
                uint32_t word = 0x7F000000u | semantic;  // no PS input (the export still names its semantic)
                for (uint32_t f = 0; f < inputs; ++f) {
                    if (f == position) continue;
                    const uint32_t control = regs[mmSPI_PS_INPUT_CNTL_0 + f];
                    if ((control & 0xFF) != semantic) continue;
                    word = 0x80000000u | semantic | (f << 8) | (control & (1u << 10) ? 1u << 16 : 0) |
                           (control & (1u << 12) ? 1u << 17 : 0);
                    break;
                }
                words[n++] = word;
            }
        }
        if (use.streamout)
            for (uint32_t buffer = 0; buffer < 4; ++buffer) words[n++] = regs[mmVGT_STRMOUT_VTX_STRIDE_0 + buffer * 4];
    } else {
        const auto& lcr = *(const LatteContextRegister*)regs;
        uint32_t types = 0;
        for (uint32_t i = 0; i < 8; i++)
            if (use.dec->pixelColorOutputMask & (1u << i)) types |= (uint32_t)GetColorBufferDataType(i, lcr) << (2 * i);
        words[n++] = types;
        if (use.unitCount) {
            const uint8_t mask = LatteMRT::GetActiveColorBufferMask(use.dec, lcr);
            for (uint32_t i = 0; i < use.unitCount; ++i) {
                const uint32_t target = fetched_target(lcr, regs, mask, use.units[i]);
                words[n++] = target == 255 ? 255 : target | (uint32_t)GetColorBufferDataType(target, lcr) << 8;
            }
        }
    }
    return hash_bytes(words.data(), n * 4, linkage ^ 0xC2B2AE3D27D4EB4Full);
}

// GX2 program -> MSL (with the upscaling fix); nullptr if the translation failed
static LatteDecompilerShader* translate_msl(const uint32_t* regs, bool vertex, LatteFetchShader* fs, uint32_t addr, uint32_t size,
                                            uint64_t base) {
    LatteShader_UpdatePSInputs((uint32*)regs);
    LatteDecompilerOptions opt;
    const auto fixes = vertex ? gfx::area_sample::Program{} : gfx::area_sample::pixel_program(mem::ptr(addr), size);
    opt.areaSampledTextures = fixes.units;
    opt.emulateSamplerLodBias = true;  // Metal samplers have no LOD bias (gfx/sampler_lod_bias.h)
    opt.sharpTextTextures = vertex ? 0 : gfx::sharp_text::pixel_units(mem::ptr(addr), size);  // (gfx/sharp_text.h)
    // the GPU's MUL/MULADD give 0*anything=0 (rsqrt(0)*0 is NaN otherwise: black letter in the Rito
    // mail sorting game); Cemu's default too. WWHD_STRICT_MUL=0 turns it off for comparisons
    static const bool strictMul = !getenv("WWHD_STRICT_MUL") || strcmp(getenv("WWHD_STRICT_MUL"), "0");
    opt.strictMul = strictMul;
    // pixel colours without NaN / infinity (LatteDecompiler.h): the thunderstorm's flash at sea blacked out
    // the 3D picture for a few frames (Vulkan's shaders.cpp). WWHD_NAN_GUARD=0: as the shader computes them
    static const bool nanGuard = !getenv("WWHD_NAN_GUARD") || strcmp(getenv("WWHD_NAN_GUARD"), "0");
    opt.finiteColorOutputs = nanGuard;
    LatteDecompilerOutput_t out{};
    if (vertex)
        LatteDecompiler_DecompileVertexShader(base, (uint32*)regs, mem::ptr(addr), size, fs, opt, &out);
    else
        LatteDecompiler_DecompilePixelShader(base, (uint32*)regs, mem::ptr(addr), size, opt, &out);
    if (!out.shader || out.shader->hasError || !out.shader->strBuf_shaderSource) return nullptr;
    LatteDecompilerShader* dec = FinishDecompiledShader(out);
    if (opt.areaSampledTextures) {
        std::string src = dec->strBuf_shaderSource->c_str();
        if (gfx::area_sample::rewrite(src, fixes, true) > 0) {
            dec->strBuf_shaderSource->reset();
            dec->strBuf_shaderSource->add(std::string_view(src));
        } else {
            LOG("[gfx] pixel shader %08X: upscaling fix not applied", addr);
        }
    }
    if (opt.sharpTextTextures) {
        std::string src = dec->strBuf_shaderSource->c_str();
        if (gfx::sharp_text::rewrite(src, opt.sharpTextTextures, true) > 0) {
            dec->strBuf_shaderSource->reset();
            dec->strBuf_shaderSource->add(std::string_view(src));
        } else {
            LOG("[gfx] pixel shader %08X: sharper text not applied", addr);
        }
    }
    return dec;
}

// verify mode: the shared shader against a translation under the current registers
static void verify_key(const uint32_t* regs, bool vertex, LatteFetchShader* fs, uint32_t addr, uint32_t size, uint64_t base,
                       uint64_t wide, const Shader* shared) {
    if (!shared->dec || !g_verified_wide.insert(wide).second) return;
    g_key_checks++;
    LatteDecompilerShader* ref = translate_msl(regs, vertex, fs, addr, size, base);
    const LatteDecompilerShader* a = shared->dec;
    const char* why = nullptr;
    if (!ref) why = "translation failed now";
    else if (strcmp(ref->strBuf_shaderSource->c_str(), a->strBuf_shaderSource->c_str())) why = "MSL differs";
    else if (memcmp(&ref->resourceMapping, &a->resourceMapping, sizeof a->resourceMapping)) why = "resource mapping differs";
    else if (memcmp(ref->textureRenderTargetIndex, a->textureRenderTargetIndex, sizeof a->textureRenderTargetIndex) ||
             memcmp(ref->textureUnitDim, a->textureUnitDim, sizeof a->textureUnitDim) ||
             memcmp(ref->textureIsIntegerFormat, a->textureIsIntegerFormat, sizeof a->textureIsIntegerFormat) ||
             memcmp(ref->textureUsesDepthCompare, a->textureUsesDepthCompare, sizeof a->textureUsesDepthCompare) ||
             memcmp(ref->textureUnitSamplerAssignment, a->textureUnitSamplerAssignment, sizeof a->textureUnitSamplerAssignment) ||
             ref->textureUnitListCount != a->textureUnitListCount ||
             memcmp(ref->textureUnitList, a->textureUnitList, sizeof a->textureUnitList))
        why = "texture metadata differs";
    else if (ref->pixelColorOutputMask != a->pixelColorOutputMask || ref->depthMask != a->depthMask ||
             ref->outputParameterMask != a->outputParameterMask)
        why = "output metadata differs";
    else {
        const auto &u = ref->uniform, &v = a->uniform;
        if (u.loc_remapped != v.loc_remapped || u.loc_uniformRegister != v.loc_uniformRegister ||
            u.count_uniformRegister != v.count_uniformRegister || u.loc_windowSpaceToClipSpaceTransform != v.loc_windowSpaceToClipSpaceTransform ||
            u.loc_alphaTestRef != v.loc_alphaTestRef || u.loc_pointSize != v.loc_pointSize || u.loc_fragCoordScale != v.loc_fragCoordScale ||
            memcmp(u.loc_framebufferFetchSize, v.loc_framebufferFetchSize, sizeof u.loc_framebufferFetchSize) ||
            u.uniformRangeSize != v.uniformRangeSize || u.list_ufTexRescale.size() != v.list_ufTexRescale.size() ||
            ref->list_remappedUniformEntries_register.size() != a->list_remappedUniformEntries_register.size() ||
            ref->list_remappedUniformEntries_bufferGroups.size() != a->list_remappedUniformEntries_bufferGroups.size())
            why = "uniform layout differs";
    }
    if (why) {
        g_key_violations++;
        LOG("[gfx shader key] VIOLATION %s %08X wide %016llx (shared from %016llx): %s", vertex ? "vs" : "ps", addr,
            (unsigned long long)wide, (unsigned long long)shared->key, why);
    }
    if (ref) {
        delete ref->strBuf_shaderSource;
        delete ref;
    }
}

// the variant of a depth-writing pixel shader without its depth output (Shader::noDepth), or nullptr. Made
// while the translation's text is still there; compiled on first use (compile_deferred).
static Shader* make_no_depth_variant(const Shader* s) {
    if (!s->dec || !s->dec->depthMask || !s->dec->strBuf_shaderSource) return nullptr;
    std::string src = s->dec->strBuf_shaderSource->c_str();
    if (!gfx::msl_depth::strip_depth_output(src)) {
        LOG("[gfx] pixel shader %016llx: depth output not found in its MSL; pipelines without a depth buffer stay unbuilt",
            (unsigned long long)s->key);
        return nullptr;
    }
    auto* v = new Shader();
    v->key = s->key;
    v->kind = s->kind;
    v->gatherUnits = s->gatherUnits;
    v->dec = new LatteDecompilerShader(*s->dec);  // bindings and outputs as translated (no owned pointers but the text)
    v->dec->depthMask = false;
    v->dec->strBuf_shaderSource = new StringBuf((uint32)src.size() + 1);
    v->dec->strBuf_shaderSource->add(std::string_view(src));
    v->state = CS_DEFERRED;
    pack_source(v);
    return v;
}

static Shader* get_shader_uncached(const uint32_t* regs, bool vertex, LatteFetchShader* fs, uint64_t fsKey) {
    uint32_t addr = regs[vertex ? mmSQ_PGM_START_VS : mmSQ_PGM_START_PS] << 8;
    uint32_t size = regs[(vertex ? mmSQ_PGM_START_VS : mmSQ_PGM_START_PS) + 1] << 3;
    if (!addr || !size) return nullptr;
    const uint64_t base = program_hash(addr, size) ^ (vertex ? 0x1111 : 0x2222);
    // the old, wide keys (WWHD_MTL_WIDE_SHADER_KEYS=1): one translation per wide key, for comparisons
    static const bool wideKeys = getenv("WWHD_MTL_WIDE_SHADER_KEYS") && strcmp(getenv("WWHD_MTL_WIDE_SHADER_KEYS"), "0");
    const uint64_t linkage = wideKeys ? wide_key(regs, vertex, base, fsKey)
                                      : linkage_key(regs, vertex, fs, base ^ (vertex ? fsKey * 31 : 0));
    ProgramUse& use = g_program_uses[linkage];
    // replayed records name shaders by their wide key: map it to the shader this state shares
    auto alias = [&](Shader* s) {
        if (!g_cache_replaying && !key_verify()) return s;
        const uint64_t wide = wide_key(regs, vertex, base, fsKey);
        if (g_shaders.emplace(wide, s).second && key_verify() && s->key != wide) verify_key(regs, vertex, fs, addr, size, base, wide, s);
        return s;
    };
    if (use.failed) return alias(use.failed);
    if (use.known) {
        auto it = g_variants.find(wideKeys ? linkage : variant_key(regs, vertex, use, linkage));
        if (it != g_variants.end()) return alias(it->second);
    }

    auto* s = new Shader();
    s->kind = gfx::program_kind(mem::ptr(addr), size, vertex);
    s->key = wide_key(regs, vertex, base, fsKey);
    g_shaders.emplace(s->key, s);
    g_translations++;
    render_objects::set_shaders(g_translations);  // crash logs, performance report
    double t0 = now_ms();
    s->dec = translate_msl(regs, vertex, fs, addr, size, base);
    if (!s->dec) {
        LOG("[gfx] %s shader %08X failed to translate", vertex ? "vertex" : "pixel", addr);
        s->state = CS_FAILED;
        use.failed = s;  // per linkage: the variant words need the program's analysis
        return s;
    }
    if (!vertex) s->gatherUnits = gfx::area_sample::gathered_units(s->dec->strBuf_shaderSource->c_str(), true);
    if (!vertex) s->noDepth = make_no_depth_variant(s);
    if (!use.known) {
        const auto& dec = *s->dec;
        use.unitCount = (uint8_t)std::clamp((int)dec.textureUnitListCount, 0, (int)LATTE_NUM_MAX_TEX_UNITS);
        for (uint32_t i = 0; i < use.unitCount; ++i) use.units[i] = std::min<uint8_t>(dec.textureUnitList[i], LATTE_NUM_MAX_TEX_UNITS - 1);
        use.exports = vertex ? dec.outputParameterMask : 0;
        use.streamout = vertex && dec.hasStreamoutBufferWrite;
        use.dec = s->dec;
        use.known = true;
    }
    g_variants.emplace(wideKeys ? linkage : variant_key(regs, vertex, use, linkage), s);
    cache_record_shader(regs, vertex);
    double t1 = now_ms();
    g_t_decompile += t1 - t0;
    const uint64_t key = s->key;
    if (getenv("WWHD_DUMP_SHADERS")) {
        mkdir("shaders", 0755);
        char name[96];
        snprintf(name, sizeof name, "shaders/%s_%08X_%016llx.metal", vertex ? "vs" : "ps", addr, (unsigned long long)key);
        if (FILE* f = fopen(name, "w")) { fputs(s->dec->strBuf_shaderSource->c_str(), f); fclose(f); }
    }
    if (shaderlib_take(s)) {
        // ready from the packaged library
    } else if (g_defer_compiles) {
        s->state = CS_DEFERRED;  // cache replay: compile on first use or gradually in the background
        g_deferred_shaders.push_back(s);
        pack_source(s);
    } else {
        compile_msl(s, s->dec->strBuf_shaderSource->c_str(), key);
    }
    g_t_msl += now_ms() - t1;
    static uint32_t count = 0;
    if (++count % 100 == 0) LOG("[gfx] %u shaders translated", count);
    return s;
}

// ---------------------------------------------------------------- conversions
static MTLBlendFactor blend_factor(uint32_t f) {
    switch (f) {
    case 0x00: return MTLBlendFactorZero;
    case 0x01: return MTLBlendFactorOne;
    case 0x02: return MTLBlendFactorSourceColor;
    case 0x03: return MTLBlendFactorOneMinusSourceColor;
    case 0x04: case 0x0B: return MTLBlendFactorSourceAlpha;
    case 0x05: case 0x0C: return MTLBlendFactorOneMinusSourceAlpha;
    case 0x06: return MTLBlendFactorDestinationAlpha;
    case 0x07: return MTLBlendFactorOneMinusDestinationAlpha;
    case 0x08: return MTLBlendFactorDestinationColor;
    case 0x09: return MTLBlendFactorOneMinusDestinationColor;
    case 0x0A: return MTLBlendFactorSourceAlphaSaturated;
    case 0x0D: return MTLBlendFactorBlendColor;
    case 0x0E: return MTLBlendFactorOneMinusBlendColor;
    case 0x0F: return MTLBlendFactorSource1Color;
    case 0x10: return MTLBlendFactorOneMinusSource1Color;
    case 0x11: return MTLBlendFactorSource1Alpha;
    case 0x12: return MTLBlendFactorOneMinusSource1Alpha;
    case 0x13: return MTLBlendFactorBlendAlpha;
    case 0x14: return MTLBlendFactorOneMinusBlendAlpha;
    default: return MTLBlendFactorOne;
    }
}
static MTLBlendOperation blend_op(uint32_t f) {
    switch (f) {
    case 1: return MTLBlendOperationSubtract;
    case 2: return MTLBlendOperationMin;
    case 3: return MTLBlendOperationMax;
    case 4: return MTLBlendOperationReverseSubtract;
    default: return MTLBlendOperationAdd;
    }
}
static MTLCompareFunction compare_func(uint32_t f) {
    static const MTLCompareFunction t[8] = {MTLCompareFunctionNever, MTLCompareFunctionLess, MTLCompareFunctionEqual,
                                            MTLCompareFunctionLessEqual, MTLCompareFunctionGreater, MTLCompareFunctionNotEqual,
                                            MTLCompareFunctionGreaterEqual, MTLCompareFunctionAlways};
    return t[f & 7];
}
static MTLStencilOperation stencil_op(uint32_t f) {
    static const MTLStencilOperation t[8] = {MTLStencilOperationKeep, MTLStencilOperationZero, MTLStencilOperationReplace,
                                             MTLStencilOperationIncrementClamp, MTLStencilOperationDecrementClamp,
                                             MTLStencilOperationInvert, MTLStencilOperationIncrementWrap,
                                             MTLStencilOperationDecrementWrap};
    return t[f & 7];
}

// ---------------------------------------------------------------- pipelines
struct Pipeline {
    id<MTLRenderPipelineState> state = nil;   // valid once status == CS_READY
    std::atomic<int> status{CS_PENDING};
    int attempts = 0;                         // builds started (render thread)
    uint64_t retryFrame = 0;                  // a failed build is retried from this frame on (0: not scheduled)
};
static std::unordered_map<uint64_t, Pipeline*> g_pipelines;

// Ambient-occlusion quirks, switchable in game (Graphics menu, O cycles; WWHD_AO_MODE=0..2 sets the start):
//   0 = as the hardware renders it
//   1 = centre depth sampled bilinear (removes the every-third-row lines)
//   2 = 1 + noise tiled per 960x540 pixel instead of per 640x360 pixel (removes the remaining
//       uneven noise bands the game's blur can't average out)
static std::atomic<int> g_ao_mode{[] {
    if (const char* e = getenv("WWHD_AO_MODE")) return atoi(e) % 3;
    return getenv("WWHD_NO_AO_QUIRK") ? 0 : 2;
}()};
int ao_mode() { return g_ao_mode.load(std::memory_order_relaxed); }
void set_ao_mode(int m) { g_ao_mode = m % 3; LOG("[gfx] ambient occlusion mode %d", m % 3); }

// Settings > Graphics > Shader compile (background_shaders.h).
// Off (default): draws whose shaders or pipeline are still compiling used to be skipped, which makes
// objects blink for a few frames after entering a new area. Instead wait for the compile, up to a
// per-frame budget (WWHD_COMPILE_WAIT_MS, default 25; the game's frame is 33 ms and the GPU needs ~4 ms
// of it; a large value makes every draw wait). Skipping is only harmless for targets the game redraws
// every frame. A draw into a target that is new or wasn't drawn in the previous frame may be the only
// one its result gets (a buffer rendered once, at a load or after a photo, or a pass's first frame),
// and a skipped one would leave that result missing for as long as the game keeps using it (issue #47:
// the light buffer sampled before its first render, black shadows for the session; the Picto Box
// colour-grading volume). Those draws wait for their compile without the budget.
// Fast: the shared classification and budget (bgshaders::classify, WWHD_BG_SHADER_WAIT_MS), as on
// Vulkan; draws it keeps exact wait without a budget.
// Pipelines built ahead of use (cache replay, head start) never wait.
static bool g_building_ahead = false;
static bool g_draw_must_run = false;  // the current draw waits for its compile without a budget
static std::unordered_map<uint32_t, gfx::TargetDrawHistory> g_target_drawn;  // Off: redrawn every frame?
static bgshaders::Verdict g_draw_verdict = bgshaders::kOff;  // ... and why (counted once a draw)
static bool g_draw_counted = false;
static uint64_t g_must_run_waits = 0;
static double g_must_run_wait_ms = 0;
// every wait for a compile (budgeted and must-run) and the budgeted ones that ran out (the draw is skipped)
static uint64_t g_compile_waits = 0, g_compile_wait_timeouts = 0;
static double g_compile_wait_ms = 0;
static bool wait_compiled(const std::atomic<int>& st) {
    static const double budgetMs = getenv("WWHD_COMPILE_WAIT_MS") ? atof(getenv("WWHD_COMPILE_WAIT_MS")) : 25.0;
    if (g_building_ahead) return st.load(std::memory_order_acquire) == CS_READY;
    static uint64_t frame = ~0ull;
    static double spent = 0;  // Off: the frame's waits
    if (frame != R.frame) { frame = R.frame; spent = 0; }
    if (st.load(std::memory_order_acquire) != CS_PENDING) return st.load(std::memory_order_acquire) == CS_READY;
    const bool fast = bgshaders::enabled();
    if (g_draw_must_run) {
        if (fast && !g_draw_counted) { g_draw_counted = true; bgshaders::exact(g_draw_verdict); }
        double t0 = now_ms();
        {
            std::unique_lock<std::mutex> lk(g_compile_mu);
            g_compile_cv.wait(lk, [&] { return st.load(std::memory_order_acquire) != CS_PENDING; });
        }
        double dt = now_ms() - t0;
        spent += dt;
        g_must_run_waits++;
        g_must_run_wait_ms += dt;
        g_compile_waits++;
        g_compile_wait_ms += dt;
        static int logged = 0;
        if (dt >= 30 && logged++ < 50)
            LOG("[gfx] frame %llu: waited %.0f ms for a compile (%s)", (unsigned long long)R.frame, dt,
                fast ? bgshaders::verdict_name(g_draw_verdict) : "draw into a target not redrawn every frame");
        return st.load(std::memory_order_acquire) == CS_READY;
    }
    if (!fast) {  // Off: the frame's budget, then the draw is skipped
        if (spent >= budgetMs) { g_compile_wait_timeouts++; return false; }
        double t0 = now_ms();
        {
            std::unique_lock<std::mutex> lk(g_compile_mu);
            g_compile_cv.wait_for(lk, std::chrono::duration<double, std::milli>(budgetMs - spent),
                                  [&] { return st.load(std::memory_order_acquire) != CS_PENDING; });
        }
        const double dt = now_ms() - t0;
        spent += dt;
        g_compile_waits++;
        g_compile_wait_ms += dt;
        if (st.load(std::memory_order_acquire) == CS_PENDING) g_compile_wait_timeouts++;
        return st.load(std::memory_order_acquire) == CS_READY;
    }
    const uint64_t left = bgshaders::budget_left_ns(R.frame);
    double t0 = now_ms();
    if (left) {
        std::unique_lock<std::mutex> lk(g_compile_mu);
        g_compile_cv.wait_for(lk, std::chrono::nanoseconds(left),
                              [&] { return st.load(std::memory_order_acquire) != CS_PENDING; });
    }
    const double dt = now_ms() - t0;
    const bool ranOut = st.load(std::memory_order_acquire) == CS_PENDING;
    bgshaders::spent(R.frame, uint64_t(dt * 1e6), ranOut);
    g_compile_waits++;
    g_compile_wait_ms += dt;
    if (ranOut) g_compile_wait_timeouts++;
    return st.load(std::memory_order_acquire) == CS_READY;
}

// Render target formats a pipeline is built for (GX2 surface formats; 0 = no attachment)
struct TargetFormats {
    uint32_t color[8] = {};
    uint32_t depth = 0;
};
static void cache_record_pipeline(const uint32_t* regs, Shader* vs, Shader* ps, uint64_t fsKey, const TargetFormats& t);

static id<MTLRenderPipelineState> get_pipeline(const uint32_t* regs, Shader* vs, Shader* ps, LatteFetchShader* fs,
                                               uint64_t fsKey, const TargetFormats& tf, unsigned backdropCoverage = 0) {
    // no depth attachment: a pixel shader that writes depth goes in without its depth output. Metal refuses
    // the pipeline otherwise and then also every other pipeline of that fragment function, depth attachment
    // or not, for the rest of the session (gfx/msl_depth_output.h)
    if (!tf.depth && ps->noDepth) {
        ps = ps->noDepth;
        retry_failed_compile(ps, g_draw_must_run);
        if (ps->state == CS_FAILED) return nil;
        compile_deferred(ps);
        if (!wait_compiled(ps->state)) return nil;
    }
    // Last pipeline: check inputs instead of rehashing per draw.
    struct LastPipe {
        Shader* vs = nullptr; Shader* ps = nullptr; LatteFetchShader* fs = nullptr;
        uint64_t fsKey = 0; TargetFormats tf{}; unsigned backdrop = 0;
        uint32_t blend[8] = {}, colorControl = 0, targetMask = 0;
        __unsafe_unretained id<MTLRenderPipelineState> state = nil;
    };
    static LastPipe last;
    if (g_memo_pipeline && last.vs == vs && last.ps == ps && last.fs == fs && last.fsKey == fsKey &&
        last.backdrop == backdropCoverage && !memcmp(&last.tf, &tf, sizeof tf) &&
        !memcmp(last.blend, &regs[REGADDR::CB_BLEND0_CONTROL], sizeof last.blend) &&
        last.colorControl == regs[REGADDR::CB_COLOR_CONTROL] && last.targetMask == regs[REGADDR::CB_TARGET_MASK])
        return last.state;
    auto remember = [&](id<MTLRenderPipelineState> state) -> id<MTLRenderPipelineState> {
        if (g_memo_pipeline) {
            last.vs = vs; last.ps = ps; last.fs = fs; last.fsKey = fsKey; last.backdrop = backdropCoverage;
            last.tf = tf;
            memcpy(last.blend, &regs[REGADDR::CB_BLEND0_CONTROL], sizeof last.blend);
            last.colorControl = regs[REGADDR::CB_COLOR_CONTROL]; last.targetMask = regs[REGADDR::CB_TARGET_MASK];
            last.state = state;
        }
        return state;
    };
    FormatInfo cfmt[8], dfmt;
    for (int i = 0; i < 8; i++)
        if (tf.color[i]) cfmt[i] = format_info(tf.color[i], false);
    if (tf.depth) dfmt = format_info(tf.depth, true);
    uint64_t h = hash_bytes(&vs, sizeof(vs));
    h = hash_bytes(&ps, sizeof(ps), h);
    h ^= fsKey;
    for (int i = 0; i < 8; i++) {
        uint32_t f = tf.color[i] ? (uint32_t)cfmt[i].pixel : 0;
        h = hash_bytes(&f, 4, h);
    }
    uint32_t df = tf.depth ? (uint32_t)dfmt.pixel : 0;
    h = hash_bytes(&df, 4, h);
    h = hash_regs(regs, REGADDR::CB_BLEND0_CONTROL, 8, h);
    h = hash_regs(regs, REGADDR::CB_COLOR_CONTROL, 1, h);
    h = hash_regs(regs, REGADDR::CB_TARGET_MASK, 1, h);
    if (backdropCoverage) h = hash_bytes(&backdropCoverage, sizeof backdropCoverage, h);
    auto it = g_pipelines.find(h);
    Pipeline* pl;
    if (it != g_pipelines.end()) {
        pl = it->second;
        // a failed build is retried a few times on later frames (see kCompileAttempts)
        if (pl->status.load(std::memory_order_acquire) != CS_FAILED || !retry_due(pl, g_draw_must_run))
            return wait_compiled(pl->status) && pl->state ? remember(pl->state) : nil;
        LOG("[gfx] retrying pipeline %016llx (attempt %d of %d)", (unsigned long long)h, pl->attempts + 1, kCompileAttempts);
        pl->status = CS_PENDING;
    } else {
        pl = new Pipeline();
        g_pipelines[h] = pl;
        render_objects::set_pipelines(g_pipelines.size());
        if (!backdropCoverage) cache_record_pipeline(regs, vs, ps, fsKey, tf);
        pipeline_groups::note_created();
        // the setup's model sweep, record only (WWHD_DSWEEP_RECORD_ONLY=1): the recipe is appended, the pipeline never
        // built; its draws are left out (nobody sees the hidden sweep)
        static const bool recordOnly = [] { const char* e = getenv("WWHD_DSWEEP_RECORD_ONLY"); return e && *e == '1'; }();
        if (recordOnly && !g_cache_replaying) {
            pl->attempts = kCompileAttempts;
            pl->status = CS_FAILED;
            return nil;
        }
    }
    const int attempt = ++pl->attempts;
    const bool injectFailure = attempt <= g_test_fail_compiles;
    auto pipelineFailed = [h, attempt](NSError* err) {
        const char* why = err ? err.localizedDescription.UTF8String : "no error given";
        LOG("[gfx] pipeline %016llx creation failed (attempt %d of %d%s): %s", (unsigned long long)h, attempt, kCompileAttempts,
            attempt < kCompileAttempts ? ", will retry" : "", why ? why : "?");
    };

    MTLRenderPipelineDescriptor* d = [MTLRenderPipelineDescriptor new];
    d.vertexFunction = vs->fn;
    d.fragmentFunction = ps->fn;
    if (!fs->mtlFetchVertexManually) {
        MTLVertexDescriptor* vd = [MTLVertexDescriptor vertexDescriptor];
        for (auto& g : fs->bufferGroups) {
            uint32_t minStride = 0;
            bool instanced = false;
            for (sint32 j = 0; j < g.attribCount; j++) {
                auto& a = g.attrib[j];
                sint32 loc = vs->dec->resourceMapping.attributeMapping[a.semanticId];
                if (loc < 0) continue;
                vd.attributes[loc].offset = a.offset;
                vd.attributes[loc].bufferIndex = GET_MTL_VERTEX_BUFFER_INDEX(a.attributeBufferIndex);
                vd.attributes[loc].format = (MTLVertexFormat)GetMtlVertexFormat(a.format);
                minStride = std::max(minStride, a.offset + GetMtlVertexFormatSize(a.format));
                if (a.fetchType == LatteConst::VertexFetchType2::INSTANCE_DATA) instanced = true;
            }
            uint32_t stride = (regs[mmSQ_VTX_ATTRIBUTE_BLOCK_START + g.attributeBufferIndex * 7 + 2] >> 11) & 0xFFFF;
            auto layout = vd.layouts[GET_MTL_VERTEX_BUFFER_INDEX(g.attributeBufferIndex)];
            if (stride == 0) {
                stride = minStride;
                layout.stepFunction = MTLVertexStepFunctionConstant;
                layout.stepRate = 0;
            } else {
                layout.stepFunction = instanced ? MTLVertexStepFunctionPerInstance : MTLVertexStepFunctionPerVertex;
            }
            layout.stride = (stride + 3) & ~3u;
        }
        d.vertexDescriptor = vd;
    }
    uint32_t blendMask = (regs[REGADDR::CB_COLOR_CONTROL] >> 8) & 0xFF;
    uint32_t targetMask = regs[REGADDR::CB_TARGET_MASK];
    for (int i = 0; i < 8; i++) {
        if (!tf.color[i]) continue;
        auto ca = d.colorAttachments[i];
        ca.pixelFormat = cfmt[i].pixel;
        uint32_t m = (targetMask >> (4 * i)) & 0xF;
        ca.writeMask = ((m & 1) ? MTLColorWriteMaskRed : 0) | ((m & 2) ? MTLColorWriteMaskGreen : 0) |
                       ((m & 4) ? MTLColorWriteMaskBlue : 0) | ((m & 8) ? MTLColorWriteMaskAlpha : 0);
        if ((blendMask & (1 << i)) && cfmt[i].kind == FormatInfo::FLOAT) {
            LATTE_CB_BLENDN_CONTROL b;
            uint32_t raw = regs[REGADDR::CB_BLEND0_CONTROL + i];
            memcpy(&b, &raw, 4);
            ca.blendingEnabled = YES;
            ca.rgbBlendOperation = blend_op((uint32_t)b.get_COLOR_COMB_FCN());
            ca.sourceRGBBlendFactor = blend_factor((uint32_t)b.get_COLOR_SRCBLEND());
            ca.destinationRGBBlendFactor = blend_factor((uint32_t)b.get_COLOR_DSTBLEND());
            if (b.get_SEPARATE_ALPHA_BLEND()) {
                ca.alphaBlendOperation = blend_op((uint32_t)b.get_ALPHA_COMB_FCN());
                ca.sourceAlphaBlendFactor = blend_factor((uint32_t)b.get_ALPHA_SRCBLEND());
                ca.destinationAlphaBlendFactor = blend_factor((uint32_t)b.get_ALPHA_DSTBLEND());
            } else {
                ca.alphaBlendOperation = ca.rgbBlendOperation;
                ca.sourceAlphaBlendFactor = ca.sourceRGBBlendFactor;
                ca.destinationAlphaBlendFactor = ca.destinationRGBBlendFactor;
            }
        }
    }
    if (backdropCoverage)
        gamepad_capture_coverage(d.colorAttachments[0], backdropCoverage == 2);
    if (tf.depth) {
        d.depthAttachmentPixelFormat = dfmt.pixel;
        if (dfmt.stencil) d.stencilAttachmentPixelFormat = dfmt.pixel;
    }
    if (g_sync_shaders) {
        NSError* err = nil;
        double t0 = now_ms();
        pl->state = injectFailure ? nil : [R.device newRenderPipelineStateWithDescriptor:d error:&err];
        g_t_pipeline += now_ms() - t0;
        if (!pl->state) pipelineFailed(err);
        pl->status = pl->state ? CS_READY : CS_FAILED;
        return pl->state ? remember(pl->state) : nil;
    }
    g_compiles_in_flight++;
    [R.device newRenderPipelineStateWithDescriptor:d completionHandler:^(id<MTLRenderPipelineState> p, NSError* err) {
        if (injectFailure) p = nil;
        if (!p) pipelineFailed(err);
        pl->state = p;
        compile_done(pl->status, p ? CS_READY : CS_FAILED);
        g_compiles_in_flight--;
    }];
    return wait_compiled(pl->status) && pl->state ? remember(pl->state) : nil;
}

static std::unordered_map<uint64_t, id<MTLDepthStencilState>> g_depth_states;

static id<MTLDepthStencilState> get_depth_state(const uint32_t* regs, bool hasDepth) {
    LATTE_DB_DEPTH_CONTROL dc;
    uint32_t raw = regs[REGADDR::DB_DEPTH_CONTROL];
    memcpy(&dc, &raw, 4);
    uint32_t key[3] = {raw, regs[REGADDR::DB_STENCILREFMASK] & 0xFFFF00, regs[REGADDR::DB_STENCILREFMASK_BF] & 0xFFFF00};
    uint64_t h = hash_bytes(key, 12) ^ hasDepth;
    static mtlmemo::LastMemo<uint64_t, __unsafe_unretained id<MTLDepthStencilState>> last;
    if (g_memo_sampler)
        if (const auto* hit = last.find(h); hit && *hit) return *hit;
    auto it = g_depth_states.find(h);
    if (it != g_depth_states.end()) { last.put(h, it->second); return it->second; }
    MTLDepthStencilDescriptor* d = [MTLDepthStencilDescriptor new];
    if (hasDepth && dc.get_Z_ENABLE()) {
        d.depthCompareFunction = compare_func((uint32_t)dc.get_Z_FUNC());
        d.depthWriteEnabled = dc.get_Z_WRITE_ENABLE();
    }
    if (hasDepth && dc.get_STENCIL_ENABLE()) {
        LATTE_DB_STENCILREFMASK f;
        LATTE_DB_STENCILREFMASK_BF b;
        uint32_t rf = regs[REGADDR::DB_STENCILREFMASK], rb = regs[REGADDR::DB_STENCILREFMASK_BF];
        memcpy(&f, &rf, 4);
        memcpy(&b, &rb, 4);
        MTLStencilDescriptor* front = [MTLStencilDescriptor new];
        front.stencilCompareFunction = compare_func((uint32_t)dc.get_STENCIL_FUNC_F());
        front.stencilFailureOperation = stencil_op((uint32_t)dc.get_STENCIL_FAIL_F());
        front.depthFailureOperation = stencil_op((uint32_t)dc.get_STENCIL_ZFAIL_F());
        front.depthStencilPassOperation = stencil_op((uint32_t)dc.get_STENCIL_ZPASS_F());
        front.readMask = f.get_STENCILMASK_F();
        front.writeMask = f.get_STENCILWRITEMASK_F();
        d.frontFaceStencil = front;
        if (dc.get_BACK_STENCIL_ENABLE()) {
            MTLStencilDescriptor* back = [MTLStencilDescriptor new];
            back.stencilCompareFunction = compare_func((uint32_t)dc.get_STENCIL_FUNC_B());
            back.stencilFailureOperation = stencil_op((uint32_t)dc.get_STENCIL_FAIL_B());
            back.depthFailureOperation = stencil_op((uint32_t)dc.get_STENCIL_ZFAIL_B());
            back.depthStencilPassOperation = stencil_op((uint32_t)dc.get_STENCIL_ZPASS_B());
            back.readMask = b.get_STENCILMASK_B();
            back.writeMask = b.get_STENCILWRITEMASK_B();
            d.backFaceStencil = back;
        } else {
            d.backFaceStencil = front;
        }
    }
    id<MTLDepthStencilState> s = [R.device newDepthStencilStateWithDescriptor:d];
    g_depth_states[h] = s;
    last.put(h, s);
    return s;
}

// ---------------------------------------------------------------- samplers and textures
static std::unordered_map<uint64_t, id<MTLSamplerState>> g_samplers;

static MTLSamplerAddressMode address_mode(uint32_t c) {
    switch (c) {
    case 0: return MTLSamplerAddressModeRepeat;
    case 1: return MTLSamplerAddressModeMirrorRepeat;
    case 2: return MTLSamplerAddressModeClampToEdge;
    case 3: case 5: case 7: return MTLSamplerAddressModeMirrorClampToEdge;
    default: return MTLSamplerAddressModeClampToBorderColor;
    }
}

// enhancement, toggled in game (Graphics menu or N; off by default, WWHD_ANISO=1 starts with it on): 16x anisotropic filtering on
// mipmapped, linearly filtered textures. Sharpens ground and water seen at shallow angles.
static std::atomic<bool> g_aniso{[] { const char* e = getenv("WWHD_ANISO"); return e && atoi(e) != 0; }()};
bool aniso_enabled() { return g_aniso.load(std::memory_order_relaxed); }
void set_aniso(bool v) { g_aniso = v; LOG("[gfx] anisotropic filtering %s", v ? "on" : "off"); }

// allowAniso: the bound texture is a real mipmapped asset (not a buffer the GPU rendered); the game also
// reads its screen-sized lighting/occlusion buffers through mip-filtering samplers, and anisotropy there
// blurs the screen-space effects
static id<MTLSamplerState> get_sampler(const uint32_t* w, bool allowAniso = false) {
    const bool g_aniso_force = allowAniso && aniso_enabled();
    struct SampCacheEntry { uint32_t w[3] = {}; bool force = false; bool valid = false; __unsafe_unretained id<MTLSamplerState> s = nil; };
    static mtlmemo::DirectMemo<SampCacheEntry, 64> cache;
    uint32_t idx = w[0] * 2654435761u ^ w[1] * 2246822519u ^ w[2] * 3266489917u ^ (g_aniso_force ? 0x9E3779B9u : 0);
    {
        auto& e = cache.slot(idx);
        if (g_memo_sampler && e.valid && e.force == g_aniso_force && !memcmp(e.w, w, 12)) return e.s;
    }
    auto remember = [&](id<MTLSamplerState> s) {
        auto& e = cache.slot(idx);
        memcpy(e.w, w, 12); e.force = g_aniso_force; e.valid = true; e.s = s;
        return s;
    };
    uint64_t h = hash_bytes(w, 12) ^ (g_aniso_force ? 0x5A5A5A5A5A5A5A5Aull : 0);
    auto it = g_samplers.find(h);
    if (it != g_samplers.end()) return remember(it->second);
    LATTE_SQ_TEX_SAMPLER_WORD0_0 w0;
    LATTE_SQ_TEX_SAMPLER_WORD1_0 w1;
    memcpy(&w0, &w[0], 4);
    memcpy(&w1, &w[1], 4);
    MTLSamplerDescriptor* d = [MTLSamplerDescriptor new];
    d.sAddressMode = address_mode((uint32_t)w0.get_CLAMP_X());
    d.tAddressMode = address_mode((uint32_t)w0.get_CLAMP_Y());
    d.rAddressMode = address_mode((uint32_t)w0.get_CLAMP_Z());
    // E_XY_FILTER: only POINT (0) and ANISO_POINT (4) are nearest; bilinear/bicubic/aniso-bilinear filter
    auto xy = [](uint32_t f) { return (f == 0 || f == 4) ? MTLSamplerMinMagFilterNearest : MTLSamplerMinMagFilterLinear; };
    d.magFilter = xy((uint32_t)w0.get_XY_MAG_FILTER());
    d.minFilter = xy((uint32_t)w0.get_XY_MIN_FILTER());
    uint32_t mip = (uint32_t)w0.get_MIP_FILTER();
    d.mipFilter = mip == 0 ? MTLSamplerMipFilterNotMipmapped : mip == 1 ? MTLSamplerMipFilterNearest : MTLSamplerMipFilterLinear;
    uint32_t aniso = w0.get_MAX_ANISO_RATIO();
    if (aniso) d.maxAnisotropy = std::min(1u << aniso, 16u);
    if (g_aniso_force && mip != 0 && d.minFilter == MTLSamplerMinMagFilterLinear && (uint32_t)w0.get_DEPTH_COMPARE_FUNCTION() == 0)
        d.maxAnisotropy = 16;
    d.lodMinClamp = w1.get_MIN_LOD() / 64.0f;
    d.lodMaxClamp = w1.get_MAX_LOD() / 64.0f;
    // no LOD bias here: Metal samplers can't apply it, the shader adds it (gfx/sampler_lod_bias.h)
    uint32_t border = (uint32_t)w0.get_BORDER_COLOR_TYPE();
    d.borderColor = border == 1 ? MTLSamplerBorderColorOpaqueBlack : border == 2 ? MTLSamplerBorderColorOpaqueWhite
                                                                                  : MTLSamplerBorderColorTransparentBlack;
    uint32_t cmp = (uint32_t)w0.get_DEPTH_COMPARE_FUNCTION();
    if (cmp) d.compareFunction = compare_func(cmp);
    id<MTLSamplerState> s = [R.device newSamplerStateWithDescriptor:d];
    g_samplers[h] = s;
    return remember(s);
}

static MTLTextureType texture_type_for_dim(Latte::E_DIM dim) {
    switch (dim) {
    case E_DIM::DIM_1D: return MTLTextureType1D;
    case E_DIM::DIM_3D: return MTLTextureType3D;
    case E_DIM::DIM_CUBEMAP: return MTLTextureTypeCube;
    case E_DIM::DIM_1D_ARRAY: return MTLTextureType1DArray;
    case E_DIM::DIM_2D_ARRAY: case E_DIM::DIM_2D_ARRAY_MSAA: return MTLTextureType2DArray;
    default: return MTLTextureType2D;
    }
}

static id<MTLTexture> null_texture(MTLTextureType type) {
    static std::unordered_map<int, id<MTLTexture>> cache;
    auto it = cache.find((int)type);
    if (it != cache.end()) return it->second;
    MTLTextureDescriptor* d = [MTLTextureDescriptor new];
    d.textureType = type;
    d.pixelFormat = MTLPixelFormatRGBA8Unorm;
    d.width = 1;
    d.height = 1;
    d.depth = 1;
    d.arrayLength = 1;
    d.usage = MTLTextureUsageShaderRead;
    id<MTLTexture> t = [R.device newTextureWithDescriptor:d];
    uint32_t zero = 0;
    for (int i = 0; i < (type == MTLTextureTypeCube ? 6 : 1); i++)
        [t replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 slice:i withBytes:&zero bytesPerRow:4 bytesPerImage:4];
    cache[(int)type] = t;
    return t;
}

// texture views and view memos borrow R.surfaces textures; g_view_epoch invalidates the memos
static std::unordered_map<uint64_t, id<MTLTexture>> g_views;
static mtlmemo::MemoEpoch g_view_epoch;
void forget_texture_views() { g_views.clear(); g_view_epoch.bump(); }

// Stage texture/sampler memo; borrows objects owned by R.surfaces, g_views and g_samplers.
struct StageTexMemo {
    Surface* s = nullptr; __unsafe_unretained id<MTLTexture> base = nil;
    MTLTextureType type = MTLTextureType2D; uint32_t word4 = 0, sampler[3] = {}, epoch = 0;
    bool allowAniso = false, valid = false;
    __unsafe_unretained id<MTLTexture> tex = nil;
    __unsafe_unretained id<MTLSamplerState> smp = nil;
};
static StageTexMemo g_stage_tex_memo[2][18];

static id<MTLTexture> texture_view(Surface* s, MTLTextureType type, uint32_t word4) {
    LATTE_SQ_TEX_RESOURCE_WORD4_N w4;
    memcpy(&w4, &word4, 4);
    uint32_t sel[4] = {(uint32_t)w4.get_DST_SEL_X(), (uint32_t)w4.get_DST_SEL_Y(), (uint32_t)w4.get_DST_SEL_Z(), (uint32_t)w4.get_DST_SEL_W()};
    if (g_memo_view && type == s->tex.textureType && sel[0] == 0 && sel[1] == 1 && sel[2] == 2 && sel[3] == 3)
        return s->tex;  // identity view: the Metal texture itself
    uint64_t key = (uint64_t)(uintptr_t)(__bridge void*)s->tex ^ ((uint64_t)type << 56) ^ ((uint64_t)(sel[0] | sel[1] << 4 | sel[2] << 8 | sel[3] << 12) << 40);
    auto it = g_views.find(key);
    if (it != g_views.end()) return it->second;
    static const MTLTextureSwizzle sw[8] = {MTLTextureSwizzleRed, MTLTextureSwizzleGreen, MTLTextureSwizzleBlue, MTLTextureSwizzleAlpha,
                                            MTLTextureSwizzleZero, MTLTextureSwizzleOne, MTLTextureSwizzleZero, MTLTextureSwizzleZero};
    MTLTextureSwizzleChannels ch = MTLTextureSwizzleChannelsMake(sw[sel[0]], sw[sel[1]], sw[sel[2]], sw[sel[3]]);
    NSUInteger slices = s->tex.textureType == MTLTextureTypeCube ? 6 : s->tex.arrayLength;
    if (type == MTLTextureTypeCube && slices < 6) type = s->tex.textureType;
    if ((type == MTLTextureType2D || type == MTLTextureType1D) && slices > 1) slices = 1;
    if (type == MTLTextureType2DArray && s->tex.textureType == MTLTextureType2D) slices = 1;
    if (type == MTLTextureType3D && s->tex.textureType != MTLTextureType3D) return nil;
    if (s->tex.textureType == MTLTextureType3D && type != MTLTextureType3D) return nil;
    id<MTLTexture> v;
    if (s->fmt.depth) {
        // depth formats can't be swizzled; samplers read .x
        v = [s->tex newTextureViewWithPixelFormat:s->tex.pixelFormat
                                      textureType:type
                                           levels:NSMakeRange(0, s->tex.mipmapLevelCount)
                                           slices:NSMakeRange(0, slices)];
    } else {
        v = [s->tex newTextureViewWithPixelFormat:s->tex.pixelFormat
                                      textureType:type
                                           levels:NSMakeRange(0, s->tex.mipmapLevelCount)
                                           slices:NSMakeRange(0, slices)
                                          swizzle:ch];
    }
    if (!v) {
        static int warned = 0;
        if (warned++ < 10)
            LOG("[gfx] texture view failed: %ux%u pixel %lu type %lu -> %lu", s->width, s->height, (unsigned long)s->tex.pixelFormat,
                (unsigned long)s->tex.textureType, (unsigned long)type);
    }
    g_views[key] = v;
    return v;
}

// WWHD_SNAPSHOT=1 copies uniform blocks and small vertex buffers at draw time instead of reading
// guest memory when the GPU runs (costly; the per-core scheduler removed the race it guarded against)
static const bool g_snapshot = getenv("WWHD_SNAPSHOT") != nullptr;

// ---------------------------------------------------------------- per-stage resources
// enhancement, toggled in game (Graphics menu or M; WWHD_AO_HIRES=0 starts with it off): the game
// downsamples depth to 640x360 (PS 3BB9DE00) and computes ambient occlusion from it at 960x540
// (PS 44BDFD00). The size mismatch is what leaves lines in shadowed grass. With this on, the
// downsample is drawn a second time into a private 960x540 copy and the occlusion pass reads that
// copy, one depth texel per pixel. Every other reader keeps the game's 640x360 buffer.
static std::atomic<bool> g_ao_hires{[] { const char* e = getenv("WWHD_AO_HIRES"); return !e || atoi(e) != 0; }()};
bool ao_hires_enabled() { return g_ao_hires.load(std::memory_order_relaxed); }
void set_ao_hires(bool v) { g_ao_hires = v; LOG("[gfx] full-size occlusion depth %s", v ? "on" : "off"); }
static bool g_hires_redraw = false;          // inside the second draw of the downsample
static uint32_t g_hires_src = 0;             // guest address of the game's 640x360 buffer
static uint64_t g_hires_frame = ~0ull;       // frame the private copy was last drawn
static Surface g_hires_color, g_hires_depth;

static Surface* hires_surface(Surface& dst, const Surface* like) {
    uint32_t w = like->width * 3 / 2, h = like->height * 3 / 2;
    // texture: 1.5x the game's buffer as allocated (which may already be scaled for the internal resolution;
    // Full-size torchlight doubles the depth copy, target_scale, and the private copy keeps the AO pass's size)
    const uint32_t light = like->sizeClaim.size == gfx::TargetSize::Light && render::full_light() ? 2 : 1;
    uint32_t pw = (uint32_t)like->tex.width * 3 / (2 * light), ph = (uint32_t)like->tex.height * 3 / (2 * light);
    if (!dst.tex || dst.width != w || dst.height != h || dst.tex.width != pw || dst.tex.height != ph ||
        dst.fmt.pixel != like->fmt.pixel) {
        MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:like->fmt.pixel width:pw height:ph
                                                                                 mipmapped:NO];
        d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead | MTLTextureUsagePixelFormatView;
        d.storageMode = MTLStorageModePrivate;
        dst = *like;
        dst.mipChain.reset();
        dst.tex = [R.device newTextureWithDescriptor:d];
        dst.addr = 0;  // private: never found by address lookups
        dst.width = w;
        dst.height = h;
        dst.slices = 1;
        dst.mips = 1;
        dst.sx = (float)pw / w;
        dst.sy = (float)ph / h;
        // private textures start with undefined contents and every pass on them loads: clear once
        // (colour 0, depth 1) so nothing the redraw doesn't cover reads leftover GPU memory
        end_encoder();
        MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
        if (dst.fmt.depth) {
            rp.depthAttachment.texture = dst.tex;
            rp.depthAttachment.loadAction = MTLLoadActionClear;
            rp.depthAttachment.clearDepth = 1.0;
            rp.depthAttachment.storeAction = MTLStoreActionStore;
            if (dst.fmt.stencil) {
                rp.stencilAttachment.texture = dst.tex;
                rp.stencilAttachment.loadAction = MTLLoadActionClear;
                rp.stencilAttachment.clearStencil = 0;
                rp.stencilAttachment.storeAction = MTLStoreActionStore;
            }
        } else {
            rp.colorAttachments[0].texture = dst.tex;
            rp.colorAttachments[0].loadAction = MTLLoadActionClear;
            rp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
            rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        }
        [[command_buffer() renderCommandEncoderWithDescriptor:rp] endEncoding];
    }
    return &dst;
}

// pixels of the current render target per guest pixel (viewport/scissor/fragment-coordinate scale)
static float g_target_kx = 1.0f, g_target_ky = 1.0f;

// Encoder state cache: skip redundant binds. WWHD_MTL_STATE_DEDUP=0 disables.
static const bool g_state_dedup = mtlmemo::env_on(getenv("WWHD_MTL_STATE_DEDUP"));
static const bool g_support_reuse = mtlmemo::env_on(getenv("WWHD_MTL_SUPPORT_REUSE"));
constexpr int kBindSlots = 32;
template <class T> struct EncValue { bool set = false; T v{}; };
template <class T, class Set>
static inline void cache_set(EncValue<T>& c, const T& v, Set&& set) {
    if (g_state_dedup && c.set && !memcmp(&c.v, &v, sizeof(T))) return;
    set();
    if (g_state_dedup) c.v = v, c.set = true;
}
struct EncBlend { float v[4]; };
struct EncBias { float bias, scale, clamp; };
// Borrowed ids are owned by R.surfaces, the g_* caches, g_pool_* and the open command buffer.
struct EncCache {
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = nil;
    EncValue<__unsafe_unretained id<MTLRenderPipelineState>> pipe;
    EncValue<__unsafe_unretained id<MTLDepthStencilState>> depth;
    EncValue<uint64_t> stencil;  // front | back << 32
    EncValue<EncBlend> blend;
    EncValue<MTLCullMode> cull;
    EncValue<MTLWinding> wind;
    EncValue<EncBias> bias;
    EncValue<MTLDepthClipMode> clip;
    EncValue<MTLViewport> vp;
    EncValue<MTLScissorRect> sc;
};
struct EncBinds {
    struct Slot {
        __unsafe_unretained id<MTLBuffer> buf = nil;
        __unsafe_unretained id<MTLTexture> tex = nil;
        __unsafe_unretained id<MTLSamplerState> smp = nil;
        NSUInteger off = 0;
        bool bytes = false;
        std::vector<uint8_t> data;
    };
    Slot bind[2][kBindSlots];
};
static EncCache g_enc;
static EncBinds g_binds;
static void reset_enc_cache(__unsafe_unretained id<MTLRenderCommandEncoder> enc = nil) {
    g_enc = {};
    g_enc.enc = enc;
    for (auto& row : g_binds.bind) for (auto& s : row) {
        s.buf = nil; s.tex = nil; s.smp = nil; s.off = 0; s.bytes = false; s.data.clear();
    }
}
static inline void set_pipeline_cached(__unsafe_unretained id<MTLRenderCommandEncoder> enc, __unsafe_unretained id<MTLRenderPipelineState> pipe) {
    cache_set(g_enc.pipe, pipe, [&] { [enc setRenderPipelineState:pipe]; });
}
static inline void set_depth_state_cached(__unsafe_unretained id<MTLRenderCommandEncoder> enc, __unsafe_unretained id<MTLDepthStencilState> ds) {
    cache_set(g_enc.depth, ds, [&] { [enc setDepthStencilState:ds]; });
}
static inline void set_stencil_ref_cached(__unsafe_unretained id<MTLRenderCommandEncoder> enc, uint32_t front, uint32_t back) {
    cache_set(g_enc.stencil, uint64_t(front) | uint64_t(back) << 32,
              [&] { [enc setStencilFrontReferenceValue:front backReferenceValue:back]; });
}
static inline void set_blend_color_cached(__unsafe_unretained id<MTLRenderCommandEncoder> enc, const float c[4]) {
    cache_set(g_enc.blend, EncBlend{{c[0], c[1], c[2], c[3]}},
              [&] { [enc setBlendColorRed:c[0] green:c[1] blue:c[2] alpha:c[3]]; });
}
static inline void set_cull_cached(__unsafe_unretained id<MTLRenderCommandEncoder> enc, MTLCullMode c) {
    cache_set(g_enc.cull, c, [&] { [enc setCullMode:c]; });
}
static inline void set_winding_cached(__unsafe_unretained id<MTLRenderCommandEncoder> enc, MTLWinding w) {
    cache_set(g_enc.wind, w, [&] { [enc setFrontFacingWinding:w]; });
}
static inline void set_depth_bias_cached(__unsafe_unretained id<MTLRenderCommandEncoder> enc, float bias, float slope, float clamp) {
    cache_set(g_enc.bias, EncBias{bias, slope, clamp}, [&] { [enc setDepthBias:bias slopeScale:slope clamp:clamp]; });
}
static inline void set_clip_mode_cached(__unsafe_unretained id<MTLRenderCommandEncoder> enc, MTLDepthClipMode m) {
    cache_set(g_enc.clip, m, [&] { [enc setDepthClipMode:m]; });
}
static inline void set_viewport_cached(__unsafe_unretained id<MTLRenderCommandEncoder> enc, const MTLViewport& v) {
    cache_set(g_enc.vp, v, [&] { [enc setViewport:v]; });
}
static inline void set_scissor_cached(__unsafe_unretained id<MTLRenderCommandEncoder> enc, const MTLScissorRect& r) {
    cache_set(g_enc.sc, r, [&] { [enc setScissorRect:r]; });
}
static inline void bind_texture_cached(__unsafe_unretained id<MTLRenderCommandEncoder> enc, bool vertex, __unsafe_unretained id<MTLTexture> tex, NSUInteger idx) {
    if (g_state_dedup && idx < kBindSlots && g_binds.bind[vertex ? 0 : 1][idx].tex == tex) return;
    if (vertex) [enc setVertexTexture:tex atIndex:idx];
    else [enc setFragmentTexture:tex atIndex:idx];
    if (g_state_dedup && idx < kBindSlots) g_binds.bind[vertex ? 0 : 1][idx].tex = tex;
}
static inline void bind_sampler_cached(__unsafe_unretained id<MTLRenderCommandEncoder> enc, bool vertex, __unsafe_unretained id<MTLSamplerState> smp, NSUInteger idx) {
    if (g_state_dedup && idx < kBindSlots && g_binds.bind[vertex ? 0 : 1][idx].smp == smp) return;
    if (vertex) [enc setVertexSamplerState:smp atIndex:idx];
    else [enc setFragmentSamplerState:smp atIndex:idx];
    if (g_state_dedup && idx < kBindSlots) g_binds.bind[vertex ? 0 : 1][idx].smp = smp;
}

static inline void bind_buffer(__unsafe_unretained id<MTLRenderCommandEncoder> encoder, bool vertex, __unsafe_unretained id<MTLBuffer> buffer,
                               NSUInteger offset, NSUInteger index, MetalDrawBindings* record) {
    const int st = vertex ? 0 : 1;
    const bool cached = g_state_dedup && index < kBindSlots;
    if (cached) {
        auto& s = g_binds.bind[st][index];
        if (!s.bytes && s.buf == buffer && s.off == offset) {
            if (record) record->buffer(vertex, buffer, offset, index);
            return;
        }
    }
    if (vertex) [encoder setVertexBuffer:buffer offset:offset atIndex:index];
    else [encoder setFragmentBuffer:buffer offset:offset atIndex:index];
    if (cached) {
        auto& s = g_binds.bind[st][index];
        s.buf = buffer; s.off = offset; s.bytes = false; s.data.clear();
    }
    if (record) record->buffer(vertex, buffer, offset, index);
}
static inline void bind_support_bytes(__unsafe_unretained id<MTLRenderCommandEncoder> encoder, bool vertex, std::vector<uint8_t>& scratch,
                                      NSUInteger index, MetalDrawBindings* record) {
    auto setBytes = [&] {
        if (vertex) [encoder setVertexBytes:scratch.data() length:scratch.size() atIndex:index];
        else [encoder setFragmentBytes:scratch.data() length:scratch.size() atIndex:index];
        if (record) record->bytes(vertex, scratch.data(), scratch.size(), index);
    };
    if (g_state_dedup && index < kBindSlots) {
        auto& s = g_binds.bind[vertex ? 0 : 1][index];
        if (s.bytes && s.data.size() == scratch.size() && (scratch.empty() || !memcmp(s.data.data(), scratch.data(), scratch.size()))) {
            if (record) record->bytes(vertex, scratch.data(), scratch.size(), index);
            return;
        }
        setBytes();
        s.buf = nil; s.off = 0; s.bytes = true; s.data = scratch;
        return;
    }
    setBytes();
}
// A texture a draw samples that is also one of its colour targets, not read through framebuffer fetch (which reads the
// pixel being drawn only, LatteDecompilerAnalyzer.cpp): a shader reading other pixels of its own target, as the game's
// FXAA pass does over the scene (#1056). Metal can't sample an attachment of the pass drawing into it, so the draw
// samples a copy made before its pass, as the Vulkan renderer does (vulkan/draw.cpp, feedback snapshots).
// [stage: 0 vertex, 1 pixel][unit]: the copy this draw samples (nil: none), and the kept copy textures
static id<MTLTexture> g_feedback[2][18];
static id<MTLTexture> g_feedback_keep[2][18];
static void feedback_copies(const uint32_t* regs, Shader* vs, Shader* ps, Surface* const* colors) {
    for (auto& stage : g_feedback)
        for (auto& t : stage) t = nil;
    id<MTLBlitCommandEncoder> blit = nil;
    for (int st = 0; st < 2; st++) {
        LatteDecompilerShader* dec = (st ? ps : vs)->dec;
        const uint32_t texBase = st ? REGADDR::SQ_TEX_RESOURCE_WORD0_N_PS : REGADDR::SQ_TEX_RESOURCE_WORD0_N_VS;
        for (int u = 0; u < dec->textureUnitListCount; u++) {
            const uint8_t unit = dec->textureUnitList[u];
            if (unit >= 18 || (st && dec->textureRenderTargetIndex[unit] != 255)) continue;
            Surface* s = sampled_texture(&regs[texBase + unit * 7], dec->textureUsesDepthCompare[unit]);
            if (!s || !s->tex) continue;
            bool attached = false;
            for (int i = 0; i < 8 && !attached; i++) attached = colors[i] && colors[i]->tex == s->tex;
            if (!attached) continue;
            id<MTLTexture> src = s->tex;
            __strong id<MTLTexture>& dst = g_feedback_keep[st][unit];
            if (!dst || dst.width != src.width || dst.height != src.height || dst.depth != src.depth ||
                dst.pixelFormat != src.pixelFormat || dst.textureType != src.textureType || dst.arrayLength != src.arrayLength ||
                dst.mipmapLevelCount != src.mipmapLevelCount || dst.sampleCount != src.sampleCount) {
                MTLTextureDescriptor* d = [MTLTextureDescriptor new];
                d.textureType = src.textureType;
                d.pixelFormat = src.pixelFormat;
                d.width = src.width, d.height = src.height, d.depth = src.depth;
                d.arrayLength = src.arrayLength, d.mipmapLevelCount = src.mipmapLevelCount, d.sampleCount = src.sampleCount;
                d.storageMode = MTLStorageModePrivate;
                d.usage = MTLTextureUsageShaderRead | MTLTextureUsagePixelFormatView;
                dst = [R.device newTextureWithDescriptor:d];
                static int logged = 0;
                if (logged++ < 8)
                    LOG("[gfx] %s shader %08X reads its own target %08X (%lux%lu) elsewhere than its pixel: drawn from a copy",
                        st ? "pixel" : "vertex", regs[st ? mmSQ_PGM_START_PS : mmSQ_PGM_START_VS] << 8, s->addr,
                        (unsigned long)src.width, (unsigned long)src.height);
            }
            if (!dst) continue;
            if (!blit) {
                end_encoder();  // (the pass is opened again by ensure_pass)
                blit = [command_buffer() blitCommandEncoder];
            }
            [blit copyFromTexture:src toTexture:dst];
            g_feedback[st][unit] = dst;
        }
    }
    if (blit) [blit endEncoding];
}

static Surface* stage_texture(const uint32_t* regs, Shader* sh, bool vertex, sint32 unit, const uint32_t* tw) {
    Surface* s = sampled_texture(tw, sh->dec->textureUsesDepthCompare[unit]);
    // the point-light passes read the buffer's depth copy on unit 0: they claim the buffer's size for it,
    // which it gets from the next time it is drawn (target_scale)
    if (!vertex && sh->kind == gfx::ProgramKind::PointLight && unit == 0 && s && s->gpuWritten)
        s->sizeClaim.request(gfx::size_request(sh->kind), R.frame);
    if (!vertex && s && g_hires_src && s->addr == g_hires_src && g_hires_frame == R.frame && ao_hires_enabled() &&
        sh->kind == gfx::ProgramKind::OcclusionPixel)
        s = &g_hires_color;
    return s;
}
static void bind_stage(__unsafe_unretained id<MTLRenderCommandEncoder> enc, const uint32_t* regs, Shader* sh, bool vertex, Surface* const* colors,
                       MetalDrawBindings* record = nullptr, Surface* const* preSurf = nullptr, const uint8_t* preValid = nullptr) {
    LatteDecompilerShader* dec = sh->dec;
    float texScale[18][2];
    for (auto& t : texScale) t[0] = t[1] = 1.0f;
    // hand-drawn mip levels (artistic_mips.h): the units sampling such a texture, and what their bias gets at the
    // target's internal resolution
    bool artistic[18] = {};
    float artisticBias = 0.0f;
    for (int i = 0; i < 8; i++)
        if (colors && colors[i]) { artisticBias = gfx::artistic_mips::resolution_bias(colors[i]->sx, colors[i]->sy); break; }
    uint32_t texGuest[18][2] = {};  // guest size per unit, for the half-size light buffer's grid
    auto& rm = dec->resourceMapping;
    uint32_t texBase = vertex ? REGADDR::SQ_TEX_RESOURCE_WORD0_N_VS : REGADDR::SQ_TEX_RESOURCE_WORD0_N_PS;
    uint32_t samplerBase = vertex ? SAMPLER_BASE_INDEX_VERTEX : SAMPLER_BASE_INDEX_PIXEL;
    const bool hasSubmitted = gx2::submitted_uniforms_active();

    // textures and samplers
    for (sint32 i = 0; i < rm.getTextureCount(); i++) {
        sint32 unit = rm.getRelativeTextureUnitFromRelativeBindingPoint(i);
        if (unit < 0) continue;
        if (!vertex && dec->textureRenderTargetIndex[unit] != 255) continue;  // read through framebuffer fetch
        uint32_t binding = rm.getTextureBaseBindingPoint() + i;
        MTLTextureType type = texture_type_for_dim(dec->textureUnitDim[unit]);
        const uint32_t* tw = &regs[texBase + unit * 7];
        const bool havePre = preSurf && preValid && unit < 18 && preValid[unit];
        Surface* s = havePre ? preSurf[unit] : stage_texture(regs, sh, vertex, unit, tw);
        __unsafe_unretained id<MTLTexture> textureBase = s ? s->tex : nil;
        if (unit < 18 && g_feedback[vertex ? 0 : 1][unit]) textureBase = g_feedback[vertex ? 0 : 1][unit];        if (s && unit < 18) {
            texScale[unit][0] = s->sx; texScale[unit][1] = s->sy;
            texGuest[unit][0] = s->width; texGuest[unit][1] = s->height;
        }
        uint32_t samplerIdx = dec->textureUnitSamplerAssignment[unit];
        const uint32_t* sw = &regs[REGADDR::SQ_TEX_SAMPLER_WORD0_0 + (samplerIdx + samplerBase) * 3];
        // quirk: the ambient-occlusion pass (PS 44BDFD00) point-samples its centre depth from a 640x360
        // buffer while drawing 960x540; every third row lands half a texel off and shows as screen-fixed
        // lines on sloped ground in shadow. Bilinear for that one fetch matches its neighbour fetches.
        uint32_t patched[3];
        if (ao_mode() >= 1 && !vertex && unit == 0 && sh->kind == gfx::ProgramKind::OcclusionPixel) {
            memcpy(patched, sw, sizeof patched);
            patched[0] = (patched[0] & ~0x7E00u) | (1u << 9) | (1u << 12);  // XY mag/min filter: bilinear
            sw = patched;
        }
        const bool allowAniso = s && !s->gpuWritten && s->mips > 1 && !s->artisticMips;
        __unsafe_unretained id<MTLTexture> tex = nil;
        __unsafe_unretained id<MTLSamplerState> smp = nil;
        auto& tm = g_stage_tex_memo[vertex ? 0 : 1][unit < 18 ? unit : 0];
        const bool hit = g_memo_view && unit < 18 && tm.valid && g_view_epoch.matches(tm.epoch) && tm.s == s &&
                         tm.base == textureBase && tm.type == type && tm.word4 == tw[4] &&
                         tm.allowAniso == allowAniso && !memcmp(tm.sampler, sw, 12);
        if (hit) {
            tex = tm.tex; smp = tm.smp;
        } else {
            if (textureBase) {
                id<MTLTexture> saved = s->tex;
                s->tex = textureBase;
                tex = texture_view(s, type, tw[4]);
                s->tex = saved;
            }
            if (!tex) tex = null_texture(type);
            smp = get_sampler(sw, allowAniso);
            if (g_memo_view && unit < 18) {
                tm.s = s; tm.base = textureBase; tm.type = type; tm.word4 = tw[4];
                memcpy(tm.sampler, sw, 12); tm.allowAniso = allowAniso; tm.tex = tex; tm.smp = smp;
                tm.epoch = g_view_epoch.value; tm.valid = true;
            }
        }
        DLOG("[draw]   %s tex%u %08X %ux%u fmt %X gpu=%d view=%d smp %08X %08X %08X", vertex ? "VS" : "PS", unit, tw[2] << 8,
             s ? s->width : 0, s ? s->height : 0, s ? s->format : 0, s ? s->gpuWritten : -1, tex != nil,
             sw[0], sw[1], sw[2]);
        if (unit < 18) artistic[unit] = s && s->artisticMips;
        // WWHD_LOD_BIAS_LOG=1: each distinct texture/sampler pair with a LOD bias, once (gfx/sampler_lod_bias.h)
        static const bool logBias = getenv("WWHD_LOD_BIAS_LOG") != nullptr;
        if (logBias && gfx::sampler_lod_bias::raw(sw[1]) != 0) {
            static std::unordered_set<uint64_t> seen;
            const uint32_t pgm = regs[vertex ? mmSQ_PGM_START_VS : mmSQ_PGM_START_PS] << 8;
            const uint32_t seenKey[5] = {pgm, (uint32_t)unit, sw[0], sw[1], tw[2]};
            if (seen.insert(hash_bytes(seenKey, sizeof seenKey)).second)
                LOG("[lod bias] %s %08X tex%u %08X %ux%u fmt %X mips %u smp %08X %08X bias %+.4f%s", vertex ? "VS" : "PS", pgm, unit,
                    tw[2] << 8, s ? s->width : 0, s ? s->height : 0, s ? s->format : 0, s ? s->mips : 0, sw[0], sw[1],
                    gfx::sampler_lod_bias::levels(sw[1]),
                    dec->uniform.loc_texLodBias[unit] >= 0 ? "" : " (not applied: no filtered sample with a level of detail)");
        }
        bind_texture_cached(enc, vertex, tex, binding);
        bind_sampler_cached(enc, vertex, smp, binding);
        if (record) { record->texture(vertex,tex,binding); record->sampler(vertex,smp,binding); }
    }

    // support buffer (uniform registers, remapped uniforms, helper values)
    if (rm.uniformVarsBufferBindingPoint >= 0) {
        uint32_t size = std::max<uint32_t>(dec->uniform.uniformRangeSize, 16);
        const uint32_t allocSize = (size + 15) & ~15u;
        struct SupportCache { const LatteDecompilerShader* dec = nullptr; std::vector<uint8_t> buf; };
        static thread_local SupportCache cache[2];
        auto& sc = cache[vertex ? 0 : 1];
        if (!g_support_reuse || sc.dec != dec || sc.buf.size() != allocSize) {
            sc.buf.assign(allocSize, 0);
            sc.dec = dec;
        } else {
            // padding / remapped blocks whose address is 0 are not written below: clear before reusing
            std::fill(sc.buf.begin(), sc.buf.end(), 0);
        }
        std::vector<uint8_t>& buf = sc.buf;
        float* f = (float*)buf.data();
        auto at = [&](sint32 loc) { return f + loc / 4; };
        if (dec->uniform.loc_alphaTestRef >= 0) {
            LATTE_SX_ALPHA_REF ref;
            uint32_t raw = regs[REGADDR::SX_ALPHA_REF];
            memcpy(&ref, &raw, 4);
            *at(dec->uniform.loc_alphaTestRef) = ref.get_ALPHA_TEST_REF();
        }
        if (dec->uniform.loc_pointSize >= 0) {
            float pw = (float)(regs[REGADDR::PA_SU_POINT_SIZE] & 0xFFFF) / 8.0f;
            *at(dec->uniform.loc_pointSize) = (pw == 0 ? 1.0f / 8.0f : pw) * g_target_kx;
        }
        uint32_t aluBase = mmSQ_ALU_CONSTANT0_0 + (vertex ? 0x400 : 0);
        uint32_t blockBase = vertex ? mmSQ_VTX_UNIFORM_BLOCK_START : mmSQ_PS_UNIFORM_BLOCK_START;
        if (dec->uniform.loc_remapped >= 0) {
            uint8_t* dst = (uint8_t*)at(dec->uniform.loc_remapped);
            // the decompiler fills only the list matching the shader's uniform mode
            for (auto& e : dec->list_remappedUniformEntries_register)
                memcpy(dst + e.mappedIndexOffset, &regs[aluBase + e.indexOffset / 4], 16);
            for (auto& g : dec->list_remappedUniformEntries_bufferGroups) {
                uint32_t addr = regs[blockBase + g.kcacheBankIdOffset / 4];
                if (!addr) continue;
                // a block of a display list: its bytes as submitted (gx2/submitted_uniforms.h);
                // entries past the block's end still read guest memory, as before
                const uint32_t blockSize = std::min<uint32_t>(regs[blockBase + g.kcacheBankIdOffset / 4 + 1] + 1, 0x10000);
                const uint8_t* submitted = hasSubmitted ? gx2::submitted_uniform_block(addr, blockSize) : nullptr;
                for (auto& e : g.entries)
                    memcpy(dst + e.mappedIndexOffset,
                           submitted && e.indexOffset + 16 <= blockSize ? submitted + e.indexOffset : mem::ptr(addr + e.indexOffset), 16);
            }
            // Apply once before the Gaussian/mip chain, preserving the game's threshold and haze.
            if (!vertex && (regs[mmSQ_PGM_START_PS] << 8) == 0x44F91200)
                render::scale_bloom_uniforms(dst, allocSize - dec->uniform.loc_remapped);
            // AO mode 2: the occlusion pass's VS (44BDF900) scales its noise coordinates by remapped[0].w
            // for a 640x360 grid; the pass draws 960x540, so tile the 4x4 noise per output pixel instead
            if (vertex && ao_mode() == 2 && sh->kind == gfx::ProgramKind::OcclusionVertex)
                ((float*)dst)[3] *= 1.5f;
            // the half-size light buffer's grid on an upscaled buffer (gfx/area_sample.h)
            for (uint32_t unit = 0; !vertex && unit < 18; unit++)
                if (sh->gatherUnits >> unit & 1)
                    gfx::area_sample::scale_gather_grid((float*)dst, (allocSize - dec->uniform.loc_remapped) / 16, texGuest[unit][0],
                                                        texGuest[unit][1], texScale[unit][0], texScale[unit][1]);
        }
        if (dec->uniform.loc_uniformRegister >= 0)
            memcpy(at(dec->uniform.loc_uniformRegister), &regs[aluBase], dec->uniform.count_uniformRegister * 16);
        if (dec->uniform.loc_windowSpaceToClipSpaceTransform >= 0) {
            float vw = 2.0f * gx2::bitsf(regs[REGADDR::PA_CL_VPORT_XSCALE]);
            float vh = -2.0f * gx2::bitsf(regs[REGADDR::PA_CL_VPORT_YSCALE]);
            float* v = at(dec->uniform.loc_windowSpaceToClipSpaceTransform);
            v[0] = vw != 0 ? 2.0f / vw : 0;
            v[1] = vh != 0 ? 2.0f / vh : 0;
        }
        if (dec->uniform.loc_fragCoordScale >= 0) {
            // the shader sees guest pixel positions
            at(dec->uniform.loc_fragCoordScale)[0] = 1.0f / g_target_kx;
            at(dec->uniform.loc_fragCoordScale)[1] = 1.0f / g_target_ky;
        }
        for (auto& e : dec->uniform.list_ufTexRescale) {
            // integer texel coordinates are guest texels: scale them to the texture as allocated
            bool ok = e.texUnit < 18;
            at(e.uniformLocation)[0] = ok ? texScale[e.texUnit][0] : 1.0f;
            at(e.uniformLocation)[1] = ok ? texScale[e.texUnit][1] : 1.0f;
        }
        // the sampler's LOD bias, which Metal samplers can't apply (gfx/sampler_lod_bias.h)
        for (int t = 0; t < 18; t++) {
            if (dec->uniform.loc_texLodBias[t] < 0) continue;
            const uint32_t samplerIdx = dec->textureUnitSamplerAssignment[t];
            const bool add = gfx::sampler_lod_bias::mode() == gfx::sampler_lod_bias::Mode::Shader && samplerIdx < 18;
            *at(dec->uniform.loc_texLodBias[t]) =
                (add ? gfx::sampler_lod_bias::host(regs[REGADDR::SQ_TEX_SAMPLER_WORD0_0 + (samplerIdx + samplerBase) * 3 + 1]) : 0.0f) +
                (artistic[t] ? artisticBias : 0.0f);
        }
        // sharper text: the target's scale for a glyph sheet (gfx/sharp_text.h)
        for (int t = 0; !vertex && t < 18; t++) {
            if (dec->uniform.loc_texSharp[t] < 0) continue;
            const uint32_t* tw = &regs[REGADDR::SQ_TEX_RESOURCE_WORD0_N_PS + t * 7];
            const bool sheet = gfx::sharp_text::glyph_sheet(tw);
            const float gain = gfx::sharp_text::gain(render::sharp_text(), sheet, g_target_kx, g_target_ky);
            *at(dec->uniform.loc_texSharp[t]) = gain;
            static const bool logText = getenv("WWHD_SHARP_TEXT_LOG") != nullptr;
            if (logText) {
                static std::unordered_set<uint64_t> seen;
                const uint32_t key[4] = {regs[mmSQ_PGM_START_PS], tw[2], tw[4], (uint32_t)(gain * 64.0f)};
                if (seen.insert(hash_bytes(key, sizeof key)).second)
                    LOG("[sharp text] PS %08X tex%d %08X fmt %02X dim %u sel %03X: %s, gain %.2f", regs[mmSQ_PGM_START_PS] << 8, t,
                        tw[2] << 8, tw[1] >> 26, tw[0] & 7, (tw[4] >> 16) & 0xFFF, sheet ? "glyph sheet" : "not a glyph sheet", gain);
            }
        }
        for (int t = 0; t < 18; t++) {
            if (dec->uniform.loc_framebufferFetchSize[t] < 0) continue;
            sint32* sz = (sint32*)at(dec->uniform.loc_framebufferFetchSize[t]);
            sz[0] = (regs[REGADDR::SQ_TEX_RESOURCE_WORD0_N_PS + t * 7] >> 19) + 1;
            sz[1] = (regs[REGADDR::SQ_TEX_RESOURCE_WORD0_N_PS + t * 7 + 1] & 0x1FFF) + 1;
        }
        if (allocSize <= 4096) {
            bind_support_bytes(enc,vertex,buf,rm.uniformVarsBufferBindingPoint,record);
        } else {
            Upload u = upload(buf.data(), allocSize);
            bind_buffer(enc,vertex,u.buf,u.offset,rm.uniformVarsBufferBindingPoint,record);
        }
    }

    // uniform blocks: snapshot at draw time. Our GPU runs a frame after the CPU built it, and games
    // rewrite uniform memory between draws, so binding guest memory directly shows later values.
    uint32_t blockBase = vertex ? mmSQ_VTX_UNIFORM_BLOCK_START : mmSQ_PS_UNIFORM_BLOCK_START;
    for (int i = 0; i < 16; i++) {
        sint32 binding = rm.uniformBuffersBindingPoint[i];
        if (binding < 0) continue;
        uint32_t addr = regs[blockBase + i * 7];
        uint32_t size = std::min<uint32_t>(regs[blockBase + i * 7 + 1] + 1, 0x10000);
        uint32_t off = 0;
        __unsafe_unretained id<MTLBuffer> gb = addr ? guest_buffer(addr, &off) : nil;
        if (!gb) continue;
        // a block of a display list: its bytes as submitted (gx2/submitted_uniforms.h), uploaded
        // once per submission and upload pool chunk (guest memory is what the GPU reads later)
        if (hasSubmitted) if (const uint8_t* submitted = gx2::submitted_uniform_block(addr, size)) {
            Upload u = submitted_upload(addr, size, submitted);
            bind_buffer(enc,vertex,u.buf,u.offset,binding,record);
            continue;
        }
        Upload u;
        if (g_snapshot || rewritten_copy(kRangeUniform, addr, size, u)) {
            if (g_snapshot) u = upload(mem::ptr(addr), size);
            bind_buffer(enc,vertex,u.buf,u.offset,binding,record);
        } else {
            bind_buffer(enc,vertex,gb,off,binding,record);
        }
    }
}

// ---------------------------------------------------------------- render pass
static bool ensure_pass(Surface* const* colors, const uint32_t* colorSlices, Surface* depth, uint32_t depthSlice) {
    if (R.enc) {
        bool same = R.passDepth == depth && (!depth || R.passDepthSlice == depthSlice);
        for (int i = 0; i < 8 && same; i++)
            same = R.passColor[i] == colors[i] && (!colors[i] || R.passColorSlice[i] == colorSlices[i]);
        if (same) return true;
    }
    end_encoder();
    MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
    bool any = false;
    for (int i = 0; i < 8; i++) {
        if (!colors[i]) continue;
        rp.colorAttachments[i].texture = colors[i]->tex;
        // a volume's slice is a depth plane
        if (colors[i]->tex.textureType == MTLTextureType3D) rp.colorAttachments[i].depthPlane = colorSlices[i];
        else rp.colorAttachments[i].slice = colorSlices[i];
        rp.colorAttachments[i].loadAction = MTLLoadActionLoad;
        rp.colorAttachments[i].storeAction = MTLStoreActionStore;
        mark_gpu_written(colors[i]);
        any = true;
    }
    if (depth) {
        rp.depthAttachment.texture = depth->tex;
        rp.depthAttachment.slice = depthSlice;
        rp.depthAttachment.loadAction = MTLLoadActionLoad;
        rp.depthAttachment.storeAction = MTLStoreActionStore;
        if (depth->fmt.stencil) {
            rp.stencilAttachment.texture = depth->tex;
            rp.stencilAttachment.slice = depthSlice;
            rp.stencilAttachment.loadAction = MTLLoadActionLoad;
            rp.stencilAttachment.storeAction = MTLStoreActionStore;
        }
        mark_gpu_written(depth);
        any = true;
    }
    if (!any) return false;
    R.enc = [command_buffer() renderCommandEncoderWithDescriptor:rp];
    reset_enc_cache(R.enc);
    for (int i = 0; i < 8; i++) {
        R.passColor[i] = colors[i];
        R.passColorSlice[i] = colorSlices[i];
    }
    R.passDepth = depth;
    R.passDepthSlice = depthSlice;
    return R.enc != nil;
}

// cloud prototype (metal_clouds.mm): opens a pass on colour target 0 of the registers (and their depth
// buffer), when the sky-cloud hook finds no open pass
bool open_target_pass(const uint32_t* regs) {
    uint32_t slice = 0, depthSlice = 0;
    Surface* colors[8] = {};
    uint32_t slices[8] = {};
    colors[0] = color_target(regs, 0, &slice);
    slices[0] = slice;
    if (!colors[0]) return false;
    Surface* depth = regs[mmDB_DEPTH_BASE] ? depth_target(regs, &depthSlice) : nullptr;
    if (depth && (depth->tex.width < colors[0]->tex.width || depth->tex.height < colors[0]->tex.height)) depth = nullptr;
    return ensure_pass(colors, slices, depth, depthSlice);
}

// ---------------------------------------------------------------- indices
// Converts guest indices (possibly big-endian, possibly a primitive type Metal lacks)
// into a 32-bit little-endian index list. Returns the Metal primitive type.
// one pass into a presized buffer; the index format is resolved once per draw, not per index
template <class Idx>
static bool expand_indices(uint32_t prim, uint32_t count, bool indexed, Idx idx, std::vector<uint32_t>& out,
                           MTLPrimitiveType& type) {
    out.clear();
    uint32_t* o;
    switch (prim) {
    case 1: type = MTLPrimitiveTypePoint; break;
    case 2: type = MTLPrimitiveTypeLine; break;
    case 3: type = MTLPrimitiveTypeLineStrip; break;
    case 4: type = MTLPrimitiveTypeTriangle; break;
    case 6: type = MTLPrimitiveTypeTriangleStrip; break;
    case 5:  // triangle fan -> list
        type = MTLPrimitiveTypeTriangle;
        out.resize(count > 2 ? size_t(count - 2) * 3 : 0);
        o = out.data();
        for (uint32_t i = 2; i < count; i++) { *o++ = idx(0); *o++ = idx(i - 1); *o++ = idx(i); }
        return true;
    case 0x13:  // quads -> list
        type = MTLPrimitiveTypeTriangle;
        out.resize(size_t(count / 4) * 6);
        o = out.data();
        for (uint32_t q = 0; q + 3 < count; q += 4) {
            uint32_t a = idx(q), b = idx(q + 1), c = idx(q + 2), d = idx(q + 3);
            *o++ = a; *o++ = b; *o++ = c; *o++ = a; *o++ = c; *o++ = d;
        }
        return true;
    case 0x14:  // quad strip -> list
        type = MTLPrimitiveTypeTriangle;
        out.resize(count >= 4 ? size_t((count - 4) / 2 + 1) * 6 : 0);
        o = out.data();
        for (uint32_t q = 0; q + 3 < count; q += 2) {
            uint32_t a = idx(q), b = idx(q + 1), c = idx(q + 2), d = idx(q + 3);
            *o++ = a; *o++ = b; *o++ = d; *o++ = a; *o++ = d; *o++ = c;
        }
        return true;
    case 0x12:  // line loop
        type = MTLPrimitiveTypeLineStrip;
        out.resize(count ? count + 1 : 0);
        for (uint32_t i = 0; i < count; i++) out[i] = idx(i);
        if (count) out[count] = idx(0);
        return true;
    default:
        return false;  // rects and adjacency primitives: not supported yet
    }
    if (indexed) {
        out.resize(count);
        for (uint32_t i = 0; i < count; i++) out[i] = idx(i);
    }
    return true;
}

static bool native_prim(uint32_t prim, MTLPrimitiveType& type) {
    switch (prim) {
    case 1: type = MTLPrimitiveTypePoint; return true;
    case 2: type = MTLPrimitiveTypeLine; return true;
    case 3: type = MTLPrimitiveTypeLineStrip; return true;
    case 4: type = MTLPrimitiveTypeTriangle; return true;
    case 6: type = MTLPrimitiveTypeTriangleStrip; return true;
    default: return false;
    }
}

static bool build_indices(uint32_t prim, uint32_t count, uint32_t indexType, uint32_t indexAddr, std::vector<uint32_t>& out,
                          MTLPrimitiveType& type) {
    if (!indexAddr) return expand_indices(prim, count, false, [](uint32_t i) { return i; }, out, type);
    const uint8_t* p = mem::ptr(indexAddr);
    switch (indexType) {
    case 0: return expand_indices(prim, count, true, [p](uint32_t i) -> uint32_t { return ((const uint16_t*)p)[i]; }, out, type);
    case 1: return expand_indices(prim, count, true, [p](uint32_t i) -> uint32_t { return ((const uint32_t*)p)[i]; }, out, type);
    case 9:
        return expand_indices(prim, count, true, [p](uint32_t i) { uint32_t v; memcpy(&v, p + 4 * i, 4); return __builtin_bswap32(v); },
                              out, type);
    default:  // 4 and anything else: big-endian 16-bit
        return expand_indices(prim, count, true, [p](uint32_t i) -> uint32_t { uint16_t v; memcpy(&v, p + 2 * i, 2); return __builtin_bswap16(v); },
                              out, type);
    }
}

// ---------------------------------------------------------------- draw

// ---------------------------------------------------------------- persistent shader cache
// Every newly translated shader and every new pipeline is appended to a recipe file: the shader
// microcode plus the register state that shaped its translation. At startup the recipes are
// replayed, so shaders and pipelines are ready before the game asks for them (macOS keeps the
// compiled Metal code in its own cache, so the replay is fast after the first time).
// WWHD_SHADER_CACHE=<file> overrides the location, WWHD_SHADER_CACHE=0 disables it.
namespace {
constexpr uint32_t kRecShader = 1, kRecPipeline = 2;
FILE* g_cache_out = nullptr;
bool g_cache_replaying = false;
bool g_cache_disabled = false;

struct PipelineRecipe {
    uint64_t vsKey, psKey, fsKey;
    TargetFormats tf;
    uint32_t blend[8], colorControl, targetMask, strides[16];
};
std::vector<PipelineRecipe> g_pending_pipelines;
// hashes of the pipeline recipes already in the cache file or head start, so a pipeline the game asks
// for before its queued recipe is built isn't appended again
std::unordered_set<uint64_t> g_known_pipelines;
// versioned file (metal_cache_file.h; WWHD_SHADER_CACHE_VERSIONING=0: the unversioned file as before)
bool cache_versioning() {
    static const bool on = [] { const char* e = getenv("WWHD_SHADER_CACHE_VERSIONING"); return !e || strcmp(e, "0"); }();
    return on;
}
// recipes of the user's own file, and those of them the background build found unresolvable (their
// shaders or fetch shader are not in the cache): tombstoned when the build is done
std::unordered_set<uint64_t> g_user_pipelines;
std::vector<uint64_t> g_stale_pipelines;

std::string cache_path() {
    if (const char* e = getenv("WWHD_SHADER_CACHE")) return e;
    const char* home = getenv("HOME");
    std::string dir = std::string(home ? home : ".") + "/Library/Caches/wwhd";
    mkdir(dir.c_str(), 0755);
    return dir + "/shaders.bin";
}

// registers saved with a shader: everything except ALU constants and unused space
bool cache_saves_reg(uint32_t r) {
    return (r >= 0x2000 && r < 0x4000) || (r >= 0xA000 && r < 0xC000) || (r >= 0xE000 && r < 0x10000);
}

void cache_write(uint32_t type, const std::vector<uint8_t>& raw) {
    if (!g_cache_out) return;
    uLongf csize = compressBound(raw.size());
    std::vector<uint8_t> comp(csize);
    if (compress2(comp.data(), &csize, raw.data(), raw.size(), 6) != Z_OK) return;
    uint32_t hdr[3] = {type, (uint32_t)raw.size(), (uint32_t)csize};
    fwrite(hdr, sizeof hdr, 1, g_cache_out);
    fwrite(comp.data(), 1, csize, g_cache_out);
    fflush(g_cache_out);
}

template <class T> void put(std::vector<uint8_t>& v, const T& x) {
    const uint8_t* p = (const uint8_t*)&x;
    v.insert(v.end(), p, p + sizeof(T));
}
template <class T> bool get(const uint8_t*& p, const uint8_t* end, T& x) {
    if (p + sizeof(T) > end) return false;
    memcpy(&x, p, sizeof(T));
    p += sizeof(T);
    return true;
}

uint32_t fetch_shader_size(const uint32_t* regs) {
    uint32_t prog = regs[mmSQ_PGM_START_FS] << 8;
    if (!prog) return 0;
    return ld32(prog) == 0x57574653 ? 16 + ld32(prog + 4) * 16 : regs[mmSQ_PGM_START_FS + 1] << 3;
}
}  // namespace

static void cache_record_shader(const uint32_t* regs, bool vertex) {
    if (g_cache_replaying || !g_cache_out) return;
    uint32_t pgm = vertex ? mmSQ_PGM_START_VS : mmSQ_PGM_START_PS;
    uint32_t addr = regs[pgm] << 8, size = regs[pgm + 1] << 3;
    uint32_t fsAddr = vertex ? regs[mmSQ_PGM_START_FS] << 8 : 0, fsSize = vertex ? fetch_shader_size(regs) : 0;
    std::vector<uint8_t> v;
    put(v, (uint32_t)vertex);
    put(v, size);
    put(v, fsSize);
    uint32_t n = 0;
    for (uint32_t r = 0; r < 0x10000; r++)
        if (regs[r] && cache_saves_reg(r)) n++;
    put(v, n);
    v.insert(v.end(), mem::ptr(addr), mem::ptr(addr) + size);
    if (fsSize) v.insert(v.end(), mem::ptr(fsAddr), mem::ptr(fsAddr) + fsSize);
    for (uint32_t r = 0; r < 0x10000; r++)
        if (regs[r] && cache_saves_reg(r)) { put(v, r); put(v, regs[r]); }
    cache_write(kRecShader, v);
}

static void cache_record_pipeline(const uint32_t* regs, Shader* vs, Shader* ps, uint64_t fsKey, const TargetFormats& t) {
    if (g_cache_replaying || !g_cache_out) return;
    PipelineRecipe r{};
    r.vsKey = vs->key;
    r.psKey = ps->key;
    r.fsKey = fsKey;
    r.tf = t;
    for (int i = 0; i < 8; i++) r.blend[i] = regs[REGADDR::CB_BLEND0_CONTROL + i];
    r.colorControl = regs[REGADDR::CB_COLOR_CONTROL];
    r.targetMask = regs[REGADDR::CB_TARGET_MASK];
    for (int i = 0; i < 16; i++) r.strides[i] = regs[mmSQ_VTX_ATTRIBUTE_BLOCK_START + i * 7 + 2];
    std::vector<uint8_t> v;
    put(v, r);
    if (!g_known_pipelines.insert(hash_bytes(v.data(), v.size())).second) return;
    cache_write(kRecPipeline, v);
}

// the system the cache was written on: compiled Metal code (the OS's own cache) is per macOS and GPU
static std::string cache_fingerprint() {
    @autoreleasepool {
        NSString* os = [[NSProcessInfo processInfo] operatingSystemVersionString];
        NSString* gpu = R.device ? R.device.name : @"?";
        return std::string("macOS ") + (os ? os.UTF8String : "?") + " | " + (gpu ? gpu.UTF8String : "?");
    }
}

// The versioned file: what its header says, and the tombstones (recipe hash -> index of the last tombstone
// naming it; a recipe recorded again after its tombstone is kept). Reads record headers only, plus the
// header and tombstone records.
struct CacheScan {
    bool hasHeader = false;
    mtlcache::Header header;
    std::unordered_map<uint64_t, size_t> tombstones;
};
static CacheScan cache_scan(const std::string& path) {
    CacheScan scan;
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return scan;
    mtlcache::Record r;
    std::vector<uint8_t> raw;
    for (size_t index = 0; mtlcache::read_record(f, r); index++) {
        if (r.type == mtlcache::kRecHeader && index == 0 && mtlcache::inflate(r, raw))
            scan.hasHeader = mtlcache::decode_header(raw.data(), raw.size(), scan.header);
        else if (r.type == mtlcache::kRecTombstone && mtlcache::inflate(r, raw))
            for (uint64_t h : mtlcache::decode_tombstone(raw)) scan.tombstones[h] = index;
    }
    fclose(f);
    return scan;
}

// load and replay the recipes; runs once on the render thread before the first draw
static void cache_load();
static void cache_load_once() {
    static bool loaded = (cache_load(), true);
    (void)loaded;
}


static void cache_load() {
    if (g_memo_reserve) {
        g_program_uses.reserve(1024); g_variants.reserve(4096); g_shaders.reserve(8192); g_fetch.reserve(1024);
        g_pipelines.reserve(4096); g_views.reserve(8192); g_samplers.reserve(1024); g_depth_states.reserve(256);
        g_user_pipelines.reserve(4096); g_pending_pipelines.reserve(4096); g_known_pipelines.reserve(65536);
        for (auto& m : g_guest_ranges) m.reserve(4096);
    }
    shaderlib_load();
    std::string path = cache_path();
    if (path == "0") { g_cache_disabled = true; return; }
    double t0 = now_ms();
    size_t shaders = 0, pipelines = 0;
    // the setup's model sweep, record only (WWHD_DSWEEP_RECORD_ONLY=1): known, so not appended again, but never
    // built. Its processes start from copies of one file and are merged by appended length
    // (tools/installer/sweep_merge.py), so they never rewrite it.
    static const bool recordOnly = [] { const char* e = getenv("WWHD_DSWEEP_RECORD_ONLY"); return e && *e == '1'; }();
    const bool versioned = cache_versioning();
    const mtlcache::Header ours = mtlcache::current(sizeof(PipelineRecipe), versioned ? cache_fingerprint() : std::string());
    CacheScan scan;
    mtlcache::Policy policy;
    if (versioned) {
        scan = cache_scan(path);
        policy = mtlcache::policy(scan.hasHeader, scan.header, ours);
    }
    // rows the rewrite leaves out besides the policy's: damaged, torn, of the wrong size, tombstoned, repeated
    size_t staleRows = 0, repeatedRows = 0;
    bool damaged = false;
    auto stalePipeline = [&](uint64_t h, size_t index) {
        auto t = scan.tombstones.find(h);
        return t != scan.tombstones.end() && t->second > index;
    };
    if (FILE* f = fopen(path.c_str(), "rb")) {
        static std::vector<uint32_t> regs(0x10000);
        std::unordered_map<std::string, uint32_t> copies;
        std::unordered_set<uint64_t> rows;
        auto guest_copy = [&](const uint8_t* src, uint32_t size) {
            uint32_t& addr = copies[std::string((const char*)src, size)];
            if (!addr) {
                addr = mem::host_alloc(size, 0x100);
                memcpy(mem::ptr(addr), src, size);
            }
            return addr;
        };
        g_cache_replaying = true;
        g_defer_compiles = true;
        uint32_t hdr[3];
        for (size_t index = 0;; index++) {
            if (fread(hdr, sizeof hdr, 1, f) != 1) break;
            std::vector<uint8_t> comp(hdr[2]), raw(hdr[1]);
            if (fread(comp.data(), 1, hdr[2], f) != hdr[2]) { damaged = true; break; }
            if (versioned && (hdr[0] == mtlcache::kRecHeader || hdr[0] == mtlcache::kRecTombstone)) continue;
            uLongf rsize = hdr[1];
            if (uncompress(raw.data(), &rsize, comp.data(), hdr[2]) != Z_OK || rsize != hdr[1]) { damaged = true; break; }
            // a repeated row (after the stale checks: a recipe recorded again after its tombstone is kept)
            auto repeated = [&] {
                if (!versioned || rows.insert(mtlcache::fnv(comp.data(), comp.size(), mtlcache::fnv(&hdr[0], 4))).second)
                    return false;
                repeatedRows++;
                return true;
            };
            const uint8_t* p = raw.data();
            const uint8_t* end = p + raw.size();
            if (hdr[0] == kRecPipeline) {
                if (!policy.pipelines) continue;
                if (versioned && raw.size() != sizeof(PipelineRecipe)) { staleRows++; continue; }
                const uint64_t h = hash_bytes(raw.data(), raw.size());
                if (versioned && stalePipeline(h, index)) { staleRows++; continue; }
                if (repeated()) continue;
                PipelineRecipe r;
                g_user_pipelines.insert(h);
                if (get(p, end, r) && g_known_pipelines.insert(h).second && !recordOnly) {
                    g_pending_pipelines.push_back(r);
                    pipelines++;
                }
                continue;
            }
            if (hdr[0] != kRecShader || !policy.shaders || repeated()) continue;
            uint32_t vertex, size, fsSize, n;
            if (!get(p, end, vertex) || !get(p, end, size) || !get(p, end, fsSize) || !get(p, end, n)) break;
            if (p + size + fsSize + n * 8 > end) break;
            // the microcode goes to guest memory so the normal translation path can read it; one copy per
            // distinct program (records repeat the same few thousand programs under many register states)
            uint32_t prog = guest_copy(p, size);
            p += size;
            uint32_t fsProg = 0;
            if (fsSize) {
                fsProg = guest_copy(p, fsSize);
                p += fsSize;
            }
            std::fill(regs.begin(), regs.end(), 0);
            for (uint32_t i = 0; i < n; i++) {
                uint32_t r, val;
                get(p, end, r);
                get(p, end, val);
                regs[r] = val;
            }
            uint32_t pgm = vertex ? mmSQ_PGM_START_VS : mmSQ_PGM_START_PS;
            regs[pgm] = prog >> 8;
            if (fsSize) regs[mmSQ_PGM_START_FS] = fsProg >> 8;
            uint64_t fsKey = 0;
            LatteFetchShader* fs = vertex ? get_fetch_shader(regs.data(), &fsKey) : nullptr;
            if (vertex && !fs) continue;
            get_shader_uncached(regs.data(), vertex, fs, fsKey);
            shaders++;
        }
        if (!damaged && fgetc(f) != EOF) damaged = true;  // a torn record header at the end
        fclose(f);
        g_cache_replaying = false;
        g_defer_compiles = false;
    }
    void headstart_load();  // shader_headstart.mm
    headstart_load();
    if (g_shaderlibs) LOG("[gfx] shader library: %zu shaders from it, %zu compiled here", g_shaderlib_hits, g_shaderlib_misses);
    if (versioned && policy.writable && !recordOnly) {
        struct stat st {};
        const bool exists = stat(path.c_str(), &st) == 0 && st.st_size > 0;
        if (exists && (policy.rewrite || staleRows || repeatedRows || damaged || !scan.tombstones.empty())) {
            // the same decisions as the replay above, applied to the file
            mtlcache::RewriteStats rs;
            const double tw = now_ms();
            std::vector<uint8_t> raw;
            const bool ok = mtlcache::rewrite(path, ours, [&](const mtlcache::Record& r, size_t index) {
                if (r.type == kRecShader) return policy.shaders;
                if (r.type != kRecPipeline) return true;  // other types: kept as they are
                if (!policy.pipelines || r.raw != sizeof(PipelineRecipe) || !mtlcache::inflate(r, raw)) return false;
                return !stalePipeline(hash_bytes(raw.data(), raw.size()), index);
            }, rs);
            LOG("[gfx] shader cache %s: %s; %zu rows kept, %zu stale and %zu repeated left out%s (%.0f ms)",
                ok ? "rewritten" : "NOT rewritten (write failed)", policy.reason ? policy.reason : "stale rows",
                rs.kept, rs.dropped, rs.duplicates, rs.damaged ? ", damaged end cut" : "",
                now_ms() - tw);
        } else if (policy.reason) {
            LOG("[gfx] shader cache: %s", policy.reason);
        }
        g_cache_out = fopen(path.c_str(), "ab");
        if (g_cache_out && !exists) {
            mtlcache::Record hr;
            if (mtlcache::make_record(mtlcache::kRecHeader, mtlcache::encode_header(ours), hr)) {
                mtlcache::write_compressed(g_cache_out, hr);
                fflush(g_cache_out);
            }
        }
    } else if (!versioned || policy.writable) {
        g_cache_out = fopen(path.c_str(), "ab");
    } else {
        LOG("[gfx] shader cache: %s", policy.reason);
    }
    if (shaders || pipelines)
        LOG("[gfx] shader cache: replayed %zu shaders, %zu pipelines queued (%.0f ms) from %s", shaders, pipelines,
            now_ms() - t0, path.c_str());
}

// the background build is done: recipes of the user's file it couldn't resolve get a tombstone, so the next
// start leaves them out of the file. Not while the head start is switched off (WWHD_HEADSTART=0): the
// user's recipes may name head-start shaders.
static void cache_tombstone_stale() {
    if (g_stale_pipelines.empty()) return;
    std::vector<uint64_t> stale;
    stale.swap(g_stale_pipelines);
    const char* hs = getenv("WWHD_HEADSTART");
    static const bool recordOnly = [] { const char* e = getenv("WWHD_DSWEEP_RECORD_ONLY"); return e && *e == '1'; }();
    if (!cache_versioning() || !g_cache_out || recordOnly || (hs && !strcmp(hs, "0"))) return;
    mtlcache::Record r;
    if (!mtlcache::make_record(mtlcache::kRecTombstone, mtlcache::encode_tombstone(stale), r)) return;
    mtlcache::write_compressed(g_cache_out, r);
    fflush(g_cache_out);
    // a live use of one of them records it again (after the tombstone, so it is kept)
    for (uint64_t h : stale) g_known_pipelines.erase(h);
    LOG("[gfx] shader cache: %zu unresolvable pipeline recipes marked stale", stale.size());
}

// build queued pipelines whose shaders have finished compiling, at most `budget` of them and only
// while fewer than `maxInFlight` compiles are running; recipes that can't be resolved are dropped
static size_t g_recipes_built, g_recipes_dropped;
static void build_pending_pipelines(int budget, int maxInFlight) {
    if (g_pending_pipelines.empty()) return;
    static std::vector<uint32_t> regs(0x10000);
    g_cache_replaying = true;
    g_building_ahead = true;
    // the queue holds ~10^5 recipes at startup; per-frame calls check a window of it and resume from a
    // cursor next frame instead of rescanning everything (`--warm-shaders` passes INT_MAX: full scan)
    static size_t cursor = 0;
    size_t scan = budget == INT_MAX ? SIZE_MAX : 2048;
    size_t i = scan != SIZE_MAX && cursor < g_pending_pipelines.size() ? cursor : 0;
    for (; i < g_pending_pipelines.size() && scan > 0 && budget > 0 && g_compiles_in_flight < maxInFlight; scan--) {
        PipelineRecipe& r = g_pending_pipelines[i];
        auto vi = g_shaders.find(r.vsKey), pi = g_shaders.find(r.psKey);
        auto fi = g_fetch.find(r.fsKey);
        auto finallyFailed = [](Shader* sh) { return sh->state == CS_FAILED && (!sh->dec || sh->attempts >= kCompileAttempts); };
        const bool missing = vi == g_shaders.end() || pi == g_shaders.end() || fi == g_fetch.end() || !fi->second;
        if (missing || finallyFailed(vi->second) || finallyFailed(pi->second)) {
            // stale only when something it names is gone: a failed compile may work on another macOS
            if (missing && cache_versioning()) {
                const uint64_t h = hash_bytes(&r, sizeof r);
                if (g_user_pipelines.count(h)) g_stale_pipelines.push_back(h);
            }
            g_pending_pipelines[i] = g_pending_pipelines.back();  // unusable recipe
            g_pending_pipelines.pop_back();
            g_recipes_dropped++;
            continue;
        }
        retry_failed_compile(vi->second);
        retry_failed_compile(pi->second);
        if (vi->second->state != CS_READY || pi->second->state != CS_READY) { i++; continue; }
        // without a depth attachment, a depth-writing pixel shader's variant goes in (get_pipeline)
        if (Shader* nd = r.tf.depth ? nullptr : pi->second->noDepth) {
            if (finallyFailed(nd)) {
                g_pending_pipelines[i] = g_pending_pipelines.back();
                g_pending_pipelines.pop_back();
                g_recipes_dropped++;
                continue;
            }
            retry_failed_compile(nd);
            compile_deferred(nd);
            if (nd->state != CS_READY) { i++; continue; }
        }
        for (int k = 0; k < 8; k++) regs[REGADDR::CB_BLEND0_CONTROL + k] = r.blend[k];
        regs[REGADDR::CB_COLOR_CONTROL] = r.colorControl;
        regs[REGADDR::CB_TARGET_MASK] = r.targetMask;
        for (int k = 0; k < 16; k++) regs[mmSQ_VTX_ATTRIBUTE_BLOCK_START + k * 7 + 2] = r.strides[k];
        get_pipeline(regs.data(), vi->second, pi->second, fi->second, r.fsKey, r.tf);
        g_pending_pipelines[i] = g_pending_pipelines.back();
        g_pending_pipelines.pop_back();
        g_recipes_built++;
        budget--;
    }
    cursor = i;
    g_building_ahead = false;
    g_cache_replaying = false;
}

// build cached pipelines whose shaders have finished compiling; a few per frame
void cache_warm_step() {
    release_compiled_sources();
    // a few background compiles per frame keep the startup burst from starving the game, and none
    // start while the game's own compiles keep the compiler busy (WWHD_BG_COMPILES, default 8 in flight)
    static const int maxInFlight = getenv("WWHD_BG_COMPILES") ? atoi(getenv("WWHD_BG_COMPILES")) : 8;
    for (int n = 0; n < 16 && !g_deferred_shaders.empty() && g_compiles_in_flight < maxInFlight;) {
        Shader* s = g_deferred_shaders.back();
        g_deferred_shaders.pop_back();
        if (s->state == CS_DEFERRED) { compile_deferred(s); n++; }
    }
    static bool queued = false;
    if (!g_pending_pipelines.empty()) queued = true;
    build_pending_pipelines(16, maxInFlight);
    if (queued && g_pending_pipelines.empty()) {
        queued = false;
        LOG("[gfx] background pipelines done by frame %llu: %zu built, %zu unresolved", (unsigned long long)R.frame,
            g_recipes_built, g_recipes_dropped);
        cache_tombstone_stale();
    }
}

enum Skip { SK_GS, SK_RASTER_KILL, SK_NO_FETCH, SK_NO_SHADER, SK_NO_TARGET, SK_PRIM, SK_PASS, SK_PIPELINE, SK_CULL, SK_SCISSOR, SK_COMPILING,
            SK_DROPPED_DEPTH, SK_DROPPED_COLOR, SK_PIPE_COMPILING, SK_COUNT };
static uint64_t g_skip[SK_COUNT];
static const char* kSkipNames[SK_COUNT] = {"geometry-shader", "raster-kill", "no-fetch-shader", "shader-failed", "no-target",
                                           "unsupported-prim", "no-pass", "pipeline-failed", "cull-all", "empty-scissor",
                                           "compiling", "dropped-depth", "dropped-color", "pipeline-compiling"};
void report_skips(bool log) {  // (log: rprof::stats_logs(); the counters are reset either way)
    char buf[512];
    int n = 0;
    for (int i = 0; i < SK_COUNT; i++)
        if (g_skip[i]) n += snprintf(buf + n, sizeof buf - n, " %s=%llu", kSkipNames[i], (unsigned long long)g_skip[i]);
    if (log && n) LOG("[gfx] skipped draws:%s", buf);
    if (log) LOG("[gfx] %zu shaders (%zu wide keys known), %zu pipelines; ms decompile %.0f, msl %.0f, pipeline %.0f", g_translations,
        g_shaders.size(), g_pipelines.size(), g_t_decompile, g_t_msl, g_t_pipeline);
    if (log && g_key_checks)
        LOG("[gfx shader key] %llu wide keys verified, %llu violations", (unsigned long long)g_key_checks,
            (unsigned long long)g_key_violations);
    // since the start: compile waits of draws (the frame's budget, WWHD_COMPILE_WAIT_MS, or without one for
    // targets not redrawn every frame), budgeted waits that ran out, and draws skipped while compiling
    if (log) LOG("[gfx] compile waits: %llu (%.0f ms in all), %llu ran out of the frame's budget; draws skipped while compiling: "
        "%llu shader, %llu pipeline", (unsigned long long)g_compile_waits, g_compile_wait_ms,
        (unsigned long long)g_compile_wait_timeouts, (unsigned long long)g_skip[SK_COMPILING],
        (unsigned long long)g_skip[SK_PIPE_COMPILING]);
    if (log && g_must_run_waits)
        LOG("[gfx] draws that waited for their compile (targets not redrawn every frame): %llu, %.0f ms in all",
            (unsigned long long)g_must_run_waits, g_must_run_wait_ms);
    extern uint64_t g_stat_full_checks, g_stat_uploads, g_stat_invalidates, g_stat_invalidated_surfaces;
    extern uint64_t g_stat_hashed_bytes;
    uint64_t faults, protectedPages;
    wwatch::take_stats(faults, protectedPages);
    if (log) LOG("[gfx] last 300 frames: %llu full texture checks (%.1f MiB hashed), %llu uploads, %llu invalidates marking %llu surfaces, "
        "%llu texture page write faults, %llu pages protected; staging: %llu levels from the upload pool (%.1f MiB), "
        "%llu own buffers (%.1f MiB)",
        (unsigned long long)g_stat_full_checks, g_stat_hashed_bytes / 1048576.0, (unsigned long long)g_stat_uploads,
        (unsigned long long)g_stat_invalidates, (unsigned long long)g_stat_invalidated_surfaces, (unsigned long long)faults,
        (unsigned long long)protectedPages, (unsigned long long)g_stat_staging_pool, g_stat_staging_pool_bytes / 1048576.0,
        (unsigned long long)g_stat_staging_buffers, g_stat_staging_buffer_bytes / 1048576.0);
    g_stat_staging_pool = g_stat_staging_pool_bytes = g_stat_staging_buffers = g_stat_staging_buffer_bytes = 0;
    g_stat_full_checks = g_stat_uploads = g_stat_invalidates = g_stat_invalidated_surfaces = g_stat_hashed_bytes = 0;
    for (int k = 0; k < kRangeKinds; k++) {
        size_t dynamicRanges = 0;
        for (auto& [key, r] : g_guest_ranges[k]) dynamicRanges += r.dynamic;
        if (log) LOG("[gfx] last 300 frames: %llu rewritten %s copies (%.1f MiB); %zu of %zu ranges rewritten by the CPU",
            (unsigned long long)g_range_copies[k], k == kRangeVertex ? "vertex buffer" : k == kRangeIndex ? "index buffer" : "uniform block",
            g_range_copy_bytes[k] / 1048576.0, dynamicRanges, g_guest_ranges[k].size());
        g_range_copies[k] = g_range_copy_bytes[k] = 0;
    }
}


// cloud research prototype (metal_clouds.mm)
bool clouds_draw(id<MTLRenderCommandEncoder> enc, const MTLViewport& vp, Surface* const* colors, const uint32_t* colorSlices,
                 Surface* depth, uint32_t depthSlice, bool (*ensure)(Surface* const*, const uint32_t*, Surface*, uint32_t));
bool clouds_sky_surface(Surface* s);
bool clouds_shadow_target(Surface* s);
bool clouds_shadow_depth(Surface* s);
void clouds_shadows_now();
void clouds_after_sky_composite(id<MTLRenderCommandEncoder> enc, const uint32_t* regs, const MTLViewport& vp, bool hasDepth,
                                id<MTLDepthStencilState> depthState, bool (*ensure)(Surface* const*, const uint32_t*, Surface*, uint32_t));
void clouds_mark_start(Surface* const* colors, const uint32_t* colorSlices, Surface* depth, uint32_t depthSlice,
                       bool (*ensure)(Surface* const*, const uint32_t*, Surface*, uint32_t));
namespace {
struct BackdropDrawReplay {
    MetalDrawBindings bindings;
    std::vector<uint32_t> indices;
    MTLPrimitiveType primitive;
    Shader* vertex = nullptr;
    Shader* pixel = nullptr;
    LatteFetchShader* fetch = nullptr;
    uint64_t fetchKey = 0;
};
BackdropDrawReplay* backdropBindings = nullptr;
struct BackdropStorage {
    id<MTLTexture> texture = nil;
    std::atomic<bool> complete{true};
};
struct BackdropCapture {
    std::shared_ptr<BackdropStorage> storage;
    std::unique_ptr<Surface> surface;
    MetalBackdropSource source;
    uint64_t ticket = 0;
    unsigned coverage = 0;
};
gamepad_backdrop::ScanCache backdropScans;
std::vector<std::shared_ptr<BackdropCapture>> pendingBackdrops;
std::vector<std::shared_ptr<BackdropStorage>> backdropPool;
std::shared_ptr<BackdropCapture> backdropCapture;
uint64_t backdropTicket = 0, lastBackdropFrame = 0;
unsigned backdropExpected = 0, backdropFinished = 0;
bool backdropScope = false, backdropFailed = false, backdropReplay = false, backdropEncoded = false;
// The textures last scanned out to the GamePad (gamepad_backdrop_scan). Only a
// pane drawn into one of them can be selected; the same menu background drawn
// into other targets (in Off-TV Play the TV's "Currently playing on Wii U
// GamePad" screen, twice per frame) is neither captured nor allowed to cancel
// the GamePad's pending capture (backdropForeign). As on Vulkan (#493).
std::array<uint64_t, 4> backdropScanned{};
unsigned backdropScannedNext = 0;
bool backdropForeign = false;
bool backdrop_gamepad_target(id<MTLTexture> texture) {
    const auto key = metal_backdrop_source_key(texture);
    return key && std::find(backdropScanned.begin(), backdropScanned.end(), key) != backdropScanned.end();
}
void backdrop_trace(const char* phase, uint64_t a=0, uint64_t b=0, uint64_t c=0) {
    static const uint64_t first=[] { const char* e=std::getenv("WWHD_GAMEPAD_BACKDROP_LOG"); return e&&*e?std::strtoull(e,nullptr,10):~uint64_t{0}; }();
    if(aspect::game_frame()<first)return;
    // Empty scanouts before a menu appears must not exhaust the pane quota.
    static unsigned logged[15]{};
    const char* phases[]={"begin","end","draw","blend","replay","clear","scan","prepare","format-reject","existing-reject","pool-reject","texture-reject","encoder-reject","release"};
    unsigned slot=0;while(slot<14 && std::strcmp(phase,phases[slot]))++slot;
    if(logged[slot]++ >= (slot>=5?16u:100u))return;
    LOG("[metal backdrop] phase=%s game=%llu render=%llu a=%llx b=%llx c=%llx",phase,
        (unsigned long long)aspect::game_frame(),(unsigned long long)R.frame,
        (unsigned long long)a,(unsigned long long)b,(unsigned long long)c);
}
unsigned capture_coverage(const uint32_t* regs) {
    if (((regs[REGADDR::CB_TARGET_MASK] & 15) & 7) != 7 || (regs[REGADDR::DB_DEPTH_CONTROL] & 7)) return 0;
    if (!((regs[REGADDR::CB_COLOR_CONTROL] >> 8) & 1)) return 2;
    LATTE_CB_BLENDN_CONTROL blend; uint32_t raw = regs[REGADDR::CB_BLEND0_CONTROL];
    memcpy(&blend, &raw, 4);
    if (blend_op(uint32_t(blend.get_COLOR_COMB_FCN())) != MTLBlendOperationAdd) return 0;
    const auto source = blend_factor(uint32_t(blend.get_COLOR_SRCBLEND()));
    const auto destination = blend_factor(uint32_t(blend.get_COLOR_DSTBLEND()));
    if (source == MTLBlendFactorOne && destination == MTLBlendFactorZero) return 2;
    return (source == MTLBlendFactorSourceAlpha || source == MTLBlendFactorOne) &&
           destination == MTLBlendFactorOneMinusSourceAlpha ? 1 : 0;
}
uint64_t backdrop_bytes(id<MTLTexture> texture) {
    if (!texture) return 0;
    return uint64_t(texture.width) * texture.height * (texture.pixelFormat == MTLPixelFormatRGBA16Float ? 8 : 4);
}
uint64_t backdrop_pool_bytes() {
    uint64_t bytes = 0;
    for (const auto& slot : backdropPool) bytes += backdrop_bytes(slot->texture);
    return bytes;
}
bool prepare_backdrop(Surface* source, unsigned coverage) {
    const auto pixel = source->tex.pixelFormat;
    backdrop_trace("prepare",pixel,(uint64_t(source->tex.width)<<32)|source->tex.height,backdropPool.size());
    const auto capturePixel = gamepad_capture_pixel_format(pixel);
    if(capturePixel == MTLPixelFormatInvalid) {backdrop_trace("format-reject",pixel);return false;}
    if (backdropCapture) {
        const bool match=backdropCapture->source.matches(source->tex) && backdropCapture->coverage == coverage;
        if(!match)backdrop_trace("existing-reject",backdropCapture->source.key(),metal_backdrop_source_key(source->tex),backdropCapture->coverage);
        return match;
    }
    auto capture = std::make_shared<BackdropCapture>();
    capture->source.texture = source->tex; capture->ticket = ++backdropTicket; capture->coverage = coverage;
    capture->surface = std::make_unique<Surface>(*source);
    auto& surface = *capture->surface;
    // At most about 1920x1080 (gamepad_backdrop::capture_extent): the replay draws
    // the same pane scaled (its guest-to-pixel factors shrink with the texture),
    // the bars cover-scale it like a full-size one.
    const auto size = gamepad_backdrop::capture_extent(unsigned(source->tex.width), unsigned(source->tex.height));
    if (!size.width || !size.height) {backdrop_trace("texture-reject",pixel,source->tex.width,source->tex.height);return false;}
    surface.sx *= float(size.width) / float(source->tex.width);
    surface.sy *= float(size.height) / float(source->tex.height);
    // Only the private Surface changes format. Pipeline metadata must match its
    // promoted texture; source identity and scanout colour encoding stay native.
    if(capturePixel != pixel) {
        surface.format = 0x20; // GX2 R16_G16_B16_A16_FLOAT
        surface.fmt = format_info(surface.format, false);
    }
    surface.addr = surface.mipAddr = 0; surface.mipChain.reset(); surface.spares.clear(); surface.levelRanges.clear();
    MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:capturePixel width:size.width height:size.height mipmapped:NO];
    d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    d.storageMode = MTLStorageModePrivate;
    // Bounded, nonblocking reuse. A slot is fenced by command completion and
    // cannot alias the committed scan or an as-yet unscanned pane. Same-queue
    // tracked-resource ordering also protects earlier presentation reads.
    for (const auto& slot : backdropPool) {
        if (!slot->complete.load(std::memory_order_acquire) || slot->texture == R.drc.backdrop) continue;
        if (std::any_of(pendingBackdrops.begin(),pendingBackdrops.end(),[&](const auto& p){return p->storage == slot;})) continue;
        capture->storage = slot; break;
    }
    if (!capture->storage) {
        if (backdropPool.size() >= 4) {
            uint64_t flags=0;unsigned index=0;
            for(const auto& slot:backdropPool) { flags|=uint64_t(slot->complete.load())<<(index*2);flags|=uint64_t(slot->texture==R.drc.backdrop)<<(index*2+1);++index; }
            backdrop_trace("pool-reject",flags,pendingBackdrops.size());return false;
        } // Edge-colour fallback, never wait on the GPU.
        capture->storage = std::make_shared<BackdropStorage>();
        backdropPool.push_back(capture->storage);
    }
    auto storage = capture->storage;
    if (!storage->texture || storage->texture.width != d.width || storage->texture.height != d.height || storage->texture.pixelFormat != capturePixel) {
        // The same byte cap as Vulkan (gamepad_backdrop::kPoolBytes): beyond it, the edge-colour fallback.
        const uint64_t wanted = uint64_t(d.width) * d.height * (capturePixel == MTLPixelFormatRGBA16Float ? 8 : 4);
        if (!gamepad_backdrop::fits_pool(backdrop_pool_bytes(), backdrop_bytes(storage->texture), wanted)) {
            backdrop_trace("pool-reject",backdrop_pool_bytes(),wanted,backdropPool.size());
            if (!storage->texture) std::erase(backdropPool, storage);
            return false;
        }
        storage->texture = [R.device newTextureWithDescriptor:d];
    }
    surface.tex = storage->texture;
    if (!surface.tex) {backdrop_trace("texture-reject",pixel,d.width,d.height);return false;}
    end_encoder();
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = surface.tex;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, coverage == 2 ? 1 : 0);
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = [command_buffer() renderCommandEncoderWithDescriptor:pass];
    if (!encoder) {backdrop_trace("encoder-reject",pixel,d.width,d.height);return false;}
    [encoder endEncoding];
    storage->complete.store(false,std::memory_order_release);
    backdropCapture = std::move(capture);
    return true;
}
}
void gamepad_backdrop_scope(const uint32_t*, bool begin) {
    if (begin) {
        backdrop_trace("begin",gamepad_backdrop::capture_enabled(),pendingBackdrops.size());
        backdropCapture.reset(); backdropExpected = backdropFinished = 0; backdropFailed = backdropForeign = false;
        backdropScope = gamepad_backdrop::capture_enabled();
    } else {
        if (backdropCapture) {
            auto capture = backdropCapture;
            // Fence after the complete tagged replay, including any earlier
            // chunked submissions. Retain storage across resize/reset.
            [command_buffer() addCompletedHandler:^(id<MTLCommandBuffer>) {
                capture->storage->complete.store(true,std::memory_order_release);
            }];
        }
        const bool complete = backdropScope && gamepad_backdrop::capture_enabled() && !backdropFailed && backdropExpected && backdropExpected == backdropFinished && backdropCapture && backdropCapture->source.valid;
        backdrop_trace("end",complete,(uint64_t(backdropExpected)<<32)|backdropFinished, (uint64_t(backdropFailed)<<1)|bool(backdropCapture));
        if (!backdropForeign || backdropCapture) metal_backdrop_finish_scope(complete,backdropScans,pendingBackdrops);
        if (complete) {
            if (pendingBackdrops.size() >= 16) { pendingBackdrops.clear(); backdropScans.reset(); }
            backdropScans.capture(backdropCapture->source.key(), backdropCapture->ticket);
            pendingBackdrops.push_back(backdropCapture);
            lastBackdropFrame = R.frame;
        }
        backdropScope = false; backdropCapture.reset();
    }
}
void gamepad_backdrop_scan(Surface* source) {
    if (const auto key = metal_backdrop_source_key(source->tex); key && !backdrop_gamepad_target(source->tex))
        backdropScanned[backdropScannedNext++ % backdropScanned.size()] = key;
    const auto selection = backdropScans.scan(metal_backdrop_source_key(source->tex));
    backdrop_trace("scan",metal_backdrop_source_key(source->tex),selection.ticket,pendingBackdrops.size());
    R.drc.backdrop = nil;
    for (const auto& capture : pendingBackdrops)
        if (capture->ticket == selection.ticket) { R.drc.backdrop = capture->surface->tex; break; }
    pendingBackdrops.clear();
}
void gamepad_backdrop_clear(Surface* source) {
    if(backdropCapture || !pendingBackdrops.empty())backdrop_trace("clear",metal_backdrop_source_key(source->tex),pendingBackdrops.size());
    if (backdropCapture && backdropCapture->source.clear(source->tex)) backdropFailed = true;
    std::erase_if(pendingBackdrops, [source](const auto& p) { return p->source.matches(source->tex); });
}
// Once per presentation (swap), outside any pane scope: as on Vulkan, turning
// the option off drops every capture at once (none is shown while off), and
// idle pool textures go after kIdleFrames presentations without a capture.
// Only completed slots are dropped; the command buffers retain what they use.
void gamepad_backdrop_maintain() {
    if (backdropScope || backdropReplay) return;
    const bool on = gamepad_backdrop::enabled.load(std::memory_order_relaxed);
    if (!gamepad_backdrop::release_idle(on, R.frame, lastBackdropFrame) || backdropPool.empty()) return;
    if (!on) { pendingBackdrops.clear(); backdropScans.reset(); R.drc.backdrop = nil; }
    const auto before = backdropPool.size();
    const auto bytes = backdrop_pool_bytes();
    std::erase_if(backdropPool, [](const auto& slot) {
        return slot->complete.load(std::memory_order_acquire) && slot->texture != R.drc.backdrop &&
            std::none_of(pendingBackdrops.begin(), pendingBackdrops.end(), [&](const auto& p) { return p->storage == slot; });
    });
    if (backdropPool.size() != before) backdrop_trace("release", before - backdropPool.size(), bytes, on);
}
void gamepad_backdrop_reset() {
    lastBackdropFrame = 0;
    backdropScope = backdropReplay = false; backdropCapture.reset(); pendingBackdrops.clear(); backdropPool.clear();
    backdropScans.reset(); R.drc.backdrop = nil;
    backdropScanned = {}; backdropScannedNext = 0; backdropForeign = false;
    gamepad_backdrop::set_capture_requested(false);
}
void draw(const uint32_t* regs, uint32_t prim, uint32_t count, uint32_t indexType, uint32_t indexAddr, uint32_t baseVertex,
          uint32_t instances) {
    const bool captureDraw = backdropScope && !backdropReplay && gamepad_backdrop::capture_enabled();
    if (captureDraw) ++backdropExpected;
    std::optional<BackdropDrawReplay> capturedBindings;
    if (captureDraw) capturedBindings.emplace();
    cache_load_once();
    R.drawCount++;
    extern uint32_t g_draws_since_commit;
    g_draws_since_commit++;
    DLOG("[draw] prim %X count %u idx %u@%08X VS %08X PS %08X CB0 %08X info %08X DB %08X depthctl %08X blend %08X mask %08X",
         prim, count, indexType, indexAddr, regs[mmSQ_PGM_START_VS] << 8, regs[mmSQ_PGM_START_PS] << 8, regs[mmCB_COLOR0_BASE],
         regs[mmCB_COLOR0_INFO], regs[mmDB_DEPTH_BASE], regs[REGADDR::DB_DEPTH_CONTROL], regs[REGADDR::CB_COLOR_CONTROL],
         regs[REGADDR::CB_TARGET_MASK]);
    if (!count || !instances) return;
    ((uint32_t*)regs)[REGADDR::VGT_PRIMITIVE_TYPE] = prim;
    if (regs[REGADDR::VGT_GS_MODE] & 3) { g_skip[SK_GS]++; return; }  // geometry shaders: not supported yet
    if (regs[REGADDR::PA_CL_CLIP_CNTL] & (1 << 22)) { g_skip[SK_RASTER_KILL]++; return; }  // rasterization disabled

    uint64_t fsKey = 0;
    LatteFetchShader* fs = backdropReplay ? backdropBindings->fetch : get_fetch_shader(regs, &fsKey);
    if (backdropReplay) fsKey = backdropBindings->fetchKey;
    if (!fs) {
        if (g_skip[SK_NO_FETCH]++ < 5) {
            uint32_t prog = regs[mmSQ_PGM_START_FS] << 8;
            LOG("[gfx] no fetch shader: FS=%08X size=%X words %08X %08X %08X %08X", prog, regs[mmSQ_PGM_START_FS + 1] << 3,
                prog ? ld32(prog) : 0, prog ? ld32(prog + 4) : 0, prog ? ld32(prog + 8) : 0, prog ? ld32(prog + 12) : 0);
        }
        return;
    }
    Shader* vs = backdropReplay ? backdropBindings->vertex : get_shader(regs, true, fs, fsKey);
    Shader* ps = backdropReplay ? backdropBindings->pixel : get_shader(regs, false, fs, fsKey);
    if (!vs || !ps || !vs->dec || !ps->dec) { g_skip[SK_NO_SHADER]++; return; }  // translation failed
    const LatteContextRegister& lcr = *(const LatteContextRegister*)regs;
    uint8_t mask = LatteMRT::GetActiveColorBufferMask(ps->dec, lcr);
    Surface* colors[8] = {};
    uint32_t colorSlices[8] = {}, depthSlice = 0;
    const auto claim = gfx::size_request(ps->kind);
    for (int i = 0; i < 8; i++)
        if (!backdropReplay && (mask & (1 << i))) colors[i] = color_target(regs, i, &colorSlices[i], claim);
    Surface* depth = !backdropReplay && LatteMRT::GetActiveDepthBufferMask(lcr) ? depth_target(regs, &depthSlice) : nullptr;
    if (backdropReplay) {
        if (!backdropCapture) return;
        colors[0] = backdropCapture->surface.get(); colorSlices[0] = 0;
        for (int i = 1; i < 8; ++i) colors[i] = nullptr;
        depth = nullptr;
    }
    if (depth && depth->width == 1280 && depth->height == 720) R.mainDepthAddr = depth->addr;
    // must this draw run even if its compile takes longer than the budget? (see wait_compiled)
    const bool fast = bgshaders::enabled();
    const bool bgOn = fast && !g_hires_redraw;  // the AO pass's hires redraw of a draw always waits
    auto writesColor = [&](int i) { return colors[i] && ((regs[REGADDR::CB_TARGET_MASK] >> (4 * i)) & 15); };
    const uint32_t depthControl = regs[REGADDR::DB_DEPTH_CONTROL];  // bit 0 stencil, bit 2 depth write
    const bool writesDepth = depth && ((depthControl & 4) || ((depthControl & 1) && depth->fmt.stencil));
    if (!fast) {  // Off: the long-standing rule (see wait_compiled)
        auto notRedrawn = [](uint32_t addr) {
            auto it = g_target_drawn.find(addr);
            return it == g_target_drawn.end() || it->second.must_wait(R.frame);
        };
        bool must = false;
        for (int i = 0; i < 8 && !must; i++)
            if ((mask & (1 << i)) && regs[mmCB_COLOR0_BASE + i]) must = notRedrawn(regs[mmCB_COLOR0_BASE + i]);
        if (!must && LatteMRT::GetActiveDepthBufferMask(lcr) && regs[mmDB_DEPTH_BASE]) must = notRedrawn(regs[mmDB_DEPTH_BASE]);
        g_draw_must_run = must;
        g_draw_verdict = bgshaders::kOff;
    } else {
        g_draw_verdict = bgshaders::kOff;  // the hires redraw: always waits
        if (bgOn) {
            bgshaders::TargetFacts written[8], depthFacts;
            int n = 0;
            for (int i = 0; i < 8; i++)
                if (writesColor(i)) written[n++] = bgshaders::tracker().facts(colors[i]->addr, R.frame);
            if (writesDepth) depthFacts = bgshaders::tracker().facts(depth->addr, R.frame);
            // the depth buffer the game's sun check peeks (peek_z) waits even before the first peek
            if (writesDepth && depth->addr == R.mainDepthAddr) depthFacts.peeked = true;
            g_draw_verdict = bgshaders::classify(bgshaders::level(), written, n, writesDepth ? &depthFacts : nullptr);
        }
        g_draw_must_run = g_draw_verdict != bgshaders::kSkippable;
        g_draw_counted = false;
    }
    struct MustRunReset { ~MustRunReset() { g_draw_must_run = false; } } mustRunReset;
    // a draw left out while its compile goes on (Shader compile Fast)
    auto leftOut = [&] {
        if (!fast) return;
        bgshaders::skipped(R.frame);
        for (int i = 0; i < 8; i++)
            if (writesColor(i)) bgshaders::tracker().left_out(colors[i]->addr, R.frame);
        if (writesDepth) bgshaders::tracker().left_out(depth->addr, R.frame);
    };
    retry_failed_compile(vs, g_draw_must_run);
    retry_failed_compile(ps, g_draw_must_run);
    if (vs->state == CS_FAILED || ps->state == CS_FAILED) { g_skip[SK_NO_SHADER]++; return; }
    compile_deferred(vs);
    compile_deferred(ps);
    if (!wait_compiled(vs->state) || !wait_compiled(ps->state)) {
        g_skip[SK_COMPILING]++;
        if (vs->state == CS_PENDING || ps->state == CS_PENDING) leftOut();
        return;
    }
    rprof::mark(rprof::kShader);

    uint32_t guestW = colors[0] ? colors[0]->width : 0;  // the game's target size (viewport registers refer to it)
    uint32_t guestH = colors[0] ? colors[0]->height : 0;
    if (g_hires_redraw) {
        g_hires_src = colors[0]->addr;
        colors[0] = hires_surface(g_hires_color, colors[0]);
        colorSlices[0] = 0;
        if (depth) { depth = hires_surface(g_hires_depth, depth); depthSlice = 0; }
    }
    // Metal requires matching attachment sizes; drop mismatching ones. Sizes here are the textures'
    // (internal resolution); kx/ky = texture pixels per guest pixel of the target.
    uint32_t w = 0, h = 0;
    float kx = 1.0f, ky = 1.0f;
    for (auto* c : colors)
        if (c) { w = (uint32_t)c->tex.width; h = (uint32_t)c->tex.height; kx = c->sx; ky = c->sy; break; }
    if (depth && w && (depth->tex.width < w || depth->tex.height < h)) { depth = nullptr; g_skip[SK_DROPPED_DEPTH]++; }
    if (!w && depth) { w = (uint32_t)depth->tex.width; h = (uint32_t)depth->tex.height; kx = depth->sx; ky = depth->sy; }
    for (auto& c : colors)
        if (c && (c->tex.width != w || c->tex.height != h)) { c = nullptr; g_skip[SK_DROPPED_COLOR]++; }
    if (!w) { g_skip[SK_NO_TARGET]++; return; }
    if (g_hires_redraw && guestW) {  // the viewport registers describe the game's smaller buffer
        kx = (float)colors[0]->tex.width / guestW;
        ky = (float)colors[0]->tex.height / guestH;  // differs from kx at other aspect ratios
    }
    g_target_kx = kx;
    g_target_ky = ky;
    rprof::mark(rprof::kTargets);

    // textures must be uploaded before the render encoder opens
    static std::vector<uint32_t> indices;  // render thread only; keeps its capacity between draws
    static std::vector<uint16_t> indices16;
    MTLPrimitiveType ptype{};
    // Native primitives and raw 16/32-bit little-endian index snapshots (no u32 expansion; a cached copy
    // when write tracking can reuse it) and swapped 16-bit big-endian u16 uploads. WWHD_MTL_NATIVE_INDICES=0 disables.
    static const bool nativeIndices = mtlmemo::env_on(getenv("WWHD_MTL_NATIVE_INDICES"));
    bool directIndex = false;
    MTLIndexType directIndexType = MTLIndexTypeUInt32;
    __unsafe_unretained id<MTLBuffer> directIndexBuffer = nil;
    NSUInteger directIndexOffset = 0;
    uint32_t directIndexCount = 0;
    if (backdropReplay) { indices = backdropBindings->indices; ptype = backdropBindings->primitive; }
    else if (nativeIndices && !captureDraw && indexAddr && (indexType == 0 || indexType == 1) &&
             native_prim(prim, ptype)) {
        const uint32_t elem = indexType == 0 ? 2 : 4;
        const uint64_t bytes = uint64_t(count) * elem;
        bool inGuest = false;
        if (bytes <= 0xFFFFFFFFu) {
            for (auto& g : R.guest) {
                const uint64_t o = uint64_t(indexAddr) - g.base;
                if (o < g.size && o + bytes <= g.size) { inGuest = true; break; }
            }
        }
        if (inGuest) {
            Upload u{nil, 0};
            bool copied = false;
            if (!g_snapshot && wwatch::active())
                copied = rewritten_copy(kRangeIndex, indexAddr, uint32_t(bytes), u, true);
            if (!copied) {
                rprof::UploadKind uploads(rprof::kUpIndex);
                u = upload(mem::ptr(indexAddr), uint32_t(bytes));
            }
            directIndex = true;
            directIndexType = indexType == 0 ? MTLIndexTypeUInt16 : MTLIndexTypeUInt32;
            directIndexCount = count;
            directIndexBuffer = u.buf;
            directIndexOffset = u.offset;
        } else if (!build_indices(prim, count, indexType, indexAddr, indices, ptype)) { g_skip[SK_PRIM]++; return; }
    } else if (nativeIndices && !captureDraw && indexAddr && indexType == 4 && native_prim(prim, ptype)) {
        // 16-bit big-endian: swap to u16 instead of expanding to u32.
        const uint8_t* p = mem::ptr(indexAddr);
        indices16.resize(count);
        for (uint32_t i = 0; i < count; i++) {
            uint16_t v; memcpy(&v, p + 2 * i, 2);
            indices16[i] = __builtin_bswap16(v);
        }
        rprof::UploadKind uploads(rprof::kUpIndex);
        Upload u = upload(indices16.data(), uint32_t(indices16.size() * 2));
        directIndex = true;
        directIndexType = MTLIndexTypeUInt16;
        directIndexCount = count;
        directIndexBuffer = u.buf;
        directIndexOffset = u.offset;
    } else if (!build_indices(prim, count, indexType, indexAddr, indices, ptype)) { g_skip[SK_PRIM]++; return; }
    if (captureDraw) {
        capturedBindings->indices = indices; capturedBindings->primitive = ptype;
        capturedBindings->vertex = vs; capturedBindings->pixel = ps;
        capturedBindings->fetch = fs; capturedBindings->fetchKey = fsKey;
    }
    rprof::mark(rprof::kIndices);
    bool samplesSky = false;  // cloud prototype: this draw reads the half-res sky buffer (its composite)
    bool readsPicture = false;  // ... or the picture the cloud shadows go into
    // Resolve sampled textures before encoding; bind_stage reuses them.
    Surface* preSurf[2][18] = {};
    uint8_t preValid[2][18] = {};
    if (!backdropReplay && !g_memo_view) {
        for (Shader* sh : {vs, ps}) {
            uint32_t texBase = sh == vs ? REGADDR::SQ_TEX_RESOURCE_WORD0_N_VS : REGADDR::SQ_TEX_RESOURCE_WORD0_N_PS;
            for (int u = 0; u < sh->dec->textureUnitListCount; u++) {
                uint8_t unit = sh->dec->textureUnitList[u];
                Surface* s = sampled_texture(&regs[texBase + unit * 7], sh->dec->textureUsesDepthCompare[unit]);
                if (s && clouds_sky_surface(s)) samplesSky = true;
                if (s && clouds_shadow_target(s)) readsPicture = true;
            }
        }
    }
    if (!backdropReplay && g_memo_view) for (int st = 0; st < 2; st++) {
        Shader* sh = st == 0 ? vs : ps;
        const bool vertex = st == 0;
        auto& rm = sh->dec->resourceMapping;
        uint32_t texBase = vertex ? REGADDR::SQ_TEX_RESOURCE_WORD0_N_VS : REGADDR::SQ_TEX_RESOURCE_WORD0_N_PS;
        uint32_t usedMask = 0;
        for (int u = 0; u < sh->dec->textureUnitListCount; u++) {
            uint8_t unit = sh->dec->textureUnitList[u];
            if (unit < 18) usedMask |= 1u << unit;
        }
        for (sint32 i = 0; i < rm.getTextureCount(); i++) {
            sint32 unit = rm.getRelativeTextureUnitFromRelativeBindingPoint(i);
            if (unit < 0 || unit >= 18) continue;
            if (!vertex && sh->dec->textureRenderTargetIndex[unit] != 255) continue;  // framebuffer fetch
            const uint32_t* tw = &regs[texBase + unit * 7];
            Surface* s = stage_texture(regs, sh, vertex, unit, tw);
            preSurf[st][unit] = s;
            preValid[st][unit] = 1;
            if (s && (usedMask >> unit & 1)) {
                samplesSky |= clouds_sky_surface(s);
                readsPicture |= clouds_shadow_target(s);
            }
        }
    }

    rprof::mark(rprof::kTextures);
    {
        static const uint64_t traceFrame = getenv("WWHD_CLOUDS_TRACE_FRAME") ? strtoull(getenv("WWHD_CLOUDS_TRACE_FRAME"), nullptr, 10) : 0;
        if (traceFrame && R.frame == traceFrame)
            LOG("[ctrace] draw %llu: target %08X %ux%u depth %08X/%p fmt %lu ps %08X sky %d picture %d prim %X count %u dctl %08X",
                (unsigned long long)R.drawCount, colors[0] ? colors[0]->addr : 0, colors[0] ? colors[0]->width : 0,
                colors[0] ? colors[0]->height : 0, depth ? depth->addr : 0, (void*)depth, depth ? (unsigned long)depth->tex.pixelFormat : 0,
                regs[mmSQ_PGM_START_PS] << 8, samplesSky, readsPicture, prim, count, regs[REGADDR::DB_DEPTH_CONTROL]);
    }
    // ... or a depth-only draw into its depth buffer is next (the game rewrites the depth there before its
    // post effects, which would lose the islands and characters)
    if (!readsPicture && !colors[0] && depth && clouds_shadow_depth(depth)) readsPicture = true;
    if (readsPicture) clouds_shadows_now();
    if (!backdropReplay) feedback_copies(regs, vs, ps, colors);
    else for (auto& stage : g_feedback) for (auto& t : stage) t = nil;
    if (!ensure_pass(colors, colorSlices, depth, depthSlice)) { g_skip[SK_PASS]++; return; }
    rprof::mark(rprof::kPass);
    if (cloud_proto::g_active_seq) {
        clouds_mark_start(colors, colorSlices, depth, depthSlice, ensure_pass);
        reset_enc_cache(R.enc);  // the cloud hooks set encoder state directly
    }
    TargetFormats tf;
    for (int i = 0; i < 8; i++)
        if (colors[i]) tf.color[i] = colors[i]->format;
    if (depth) tf.depth = depth->format;
    __unsafe_unretained id<MTLRenderPipelineState> pipe = get_pipeline(regs, vs, ps, fs, fsKey, tf, backdropReplay ? backdropCapture->coverage : 0);
    if (!pipe) {
        g_skip[SK_PIPE_COMPILING]++;
        if (!g_draw_must_run) leftOut();  // else the build failed for good
        return;
    }
    rprof::mark(rprof::kPipeline);
    __unsafe_unretained id<MTLRenderCommandEncoder> enc = R.enc;
    if (g_enc.enc != enc) reset_enc_cache(enc);
    set_pipeline_cached(enc, pipe);
    set_depth_state_cached(enc, get_depth_state(regs, depth != nullptr));
    LATTE_DB_STENCILREFMASK sf;
    LATTE_DB_STENCILREFMASK_BF sb;
    uint32_t rf = regs[REGADDR::DB_STENCILREFMASK], rb = regs[REGADDR::DB_STENCILREFMASK_BF];
    memcpy(&sf, &rf, 4);
    memcpy(&sb, &rb, 4);
    set_stencil_ref_cached(enc, sf.get_STENCILREF_F(), sb.get_STENCILREF_B());
    const float* bc = (const float*)&regs[REGADDR::CB_BLEND_RED];
    set_blend_color_cached(enc, bc);

    // rasterizer
    LATTE_PA_SU_SC_MODE_CNTL pm;
    uint32_t pmr = regs[REGADDR::PA_SU_SC_MODE_CNTL];
    memcpy(&pm, &pmr, 4);
    bool cf = pm.get_CULL_FRONT(), cb = pm.get_CULL_BACK();
    if (cf && cb) { g_skip[SK_CULL]++; return; }
    set_cull_cached(enc, cf ? MTLCullModeFront : cb ? MTLCullModeBack : MTLCullModeNone);
    set_winding_cached(enc, pm.get_FRONT_FACE() == LATTE_PA_SU_SC_MODE_CNTL::E_FRONTFACE::CCW ? MTLWindingCounterClockwise
                                                                                              : MTLWindingClockwise);
    if (pm.get_OFFSET_FRONT_ENABLED()) {
        float scale = gx2::bitsf(regs[REGADDR::PA_SU_POLY_OFFSET_FRONT_SCALE]) / 16.0f;
        float offset = gx2::bitsf(regs[REGADDR::PA_SU_POLY_OFFSET_FRONT_OFFSET]);
        float clampv = gx2::bitsf(regs[REGADDR::PA_SU_POLY_OFFSET_CLAMP]);
        set_depth_bias_cached(enc, offset, scale, clampv);
    } else {
        set_depth_bias_cached(enc, 0, 0, 0);
    }
    LATTE_PA_CL_CLIP_CNTL clipCntl;
    uint32_t clipRaw = regs[REGADDR::PA_CL_CLIP_CNTL];
    memcpy(&clipCntl, &clipRaw, 4);
    bool zclip = !clipCntl.get_ZCLIP_FAR_DISABLE();
    set_clip_mode_cached(enc, zclip ? MTLDepthClipModeClip : MTLDepthClipModeClamp);

    // viewport and scissor
    float xs = gx2::bitsf(regs[REGADDR::PA_CL_VPORT_XSCALE]), xo = gx2::bitsf(regs[REGADDR::PA_CL_VPORT_XOFFSET]);
    float ys = gx2::bitsf(regs[REGADDR::PA_CL_VPORT_YSCALE]), yo = gx2::bitsf(regs[REGADDR::PA_CL_VPORT_YOFFSET]);
    float zs = gx2::bitsf(regs[REGADDR::PA_CL_VPORT_ZSCALE]), zo = gx2::bitsf(regs[REGADDR::PA_CL_VPORT_ZOFFSET]);
    bool halfZ = clipCntl.get_DX_CLIP_SPACE_DEF();
    MTLViewport vp{xo - xs, yo + ys, xs * 2.0f, ys * -2.0f, halfZ ? zo : zo - zs, zs + zo};
    vp.originX *= kx; vp.originY *= ky; vp.width *= kx; vp.height *= ky;
    set_viewport_cached(enc, vp);
    uint32_t tl = regs[REGADDR::PA_SC_GENERIC_SCISSOR_TL], br = regs[REGADDR::PA_SC_GENERIC_SCISSOR_BR];
    auto lo = [](uint32_t v, float k, uint32_t lim) { return std::min<uint32_t>((uint32_t)std::floor(v * k + 0.01f), lim); };
    auto hi = [](uint32_t v, float k, uint32_t lim) { return std::min<uint32_t>((uint32_t)std::ceil(v * k - 0.01f), lim); };
    uint32_t sx = lo(tl & 0x7FFF, kx, w), sy = lo((tl >> 16) & 0x7FFF, ky, h);
    uint32_t ex = hi(br & 0x7FFF, kx, w), ey = hi((br >> 16) & 0x7FFF, ky, h);
    float ax, ay;
    const bool custom_scissor = (sx > 0 || sy > 0 || ex < w || ey < h);
    if (aspect::content_clip() &&
        (target_aspect_factors(regs[mmCB_COLOR0_TILE] & 0xFFFF, regs[mmCB_COLOR0_FRAG], ax, ay) ||
         (!custom_scissor && tall_gamepad::target_factors(regs[mmCB_COLOR0_TILE] & 0xFFFF, regs[mmCB_COLOR0_FRAG], ax, ay))))
        aspect::panes::clip(w, h, ax, ay, sx, sy, ex, ey);
    if (ex <= sx || ey <= sy) { g_skip[SK_SCISSOR]++; return; }
    set_scissor_cached(enc, MTLScissorRect{sx, sy, ex - sx, ey - sy});
    if (cloud_proto::g_active_seq) {
        const bool skip = clouds_draw(enc, vp, colors, colorSlices, depth, depthSlice, ensure_pass);
        reset_enc_cache(R.enc);
        if (skip) return;
    }
    rprof::mark(rprof::kRecord);
    rprof::UploadKind vertexUploads(rprof::kUpVertex);

    // vertex buffers: small ones (UI, particles, dynamic geometry) are snapshotted like uniforms;
    // large static meshes are read from guest memory directly
    static const uint32_t kSnapshotLimit = getenv("WWHD_VB_SNAPSHOT") ? (uint32_t)atoi(getenv("WWHD_VB_SNAPSHOT")) : 256 * 1024;
    if (backdropReplay) {
        backdropBindings->bindings.apply(enc);
    } else {
    for (auto& g : fs->bufferGroups) {
        uint32_t addr = regs[mmSQ_VTX_ATTRIBUTE_BLOCK_START + g.attributeBufferIndex * 7];
        uint32_t size = regs[mmSQ_VTX_ATTRIBUTE_BLOCK_START + g.attributeBufferIndex * 7 + 1] + 1;
        uint32_t off = 0;
        __unsafe_unretained id<MTLBuffer> b = guest_buffer(addr, &off);
        if (!b) continue;
        Upload u;
        if (g_snapshot && size <= kSnapshotLimit) {
            u = upload(mem::ptr(addr), size);
            bind_buffer(enc,true,u.buf,u.offset,GET_MTL_VERTEX_BUFFER_INDEX(g.attributeBufferIndex),captureDraw ? &capturedBindings->bindings : nullptr);
        } else if (rewritten_copy(kRangeVertex, addr, size, u)) {
            bind_buffer(enc,true,u.buf,u.offset,GET_MTL_VERTEX_BUFFER_INDEX(g.attributeBufferIndex),captureDraw ? &capturedBindings->bindings : nullptr);
        } else {
            bind_buffer(enc,true,b,off,GET_MTL_VERTEX_BUFFER_INDEX(g.attributeBufferIndex),captureDraw ? &capturedBindings->bindings : nullptr);
        }
    }
    rprof::mark(rprof::kVertex);
    {
        rprof::UploadKind uploads(rprof::kUpUbo);  // Metal: uniform snapshots and bindings of both stages
        R.binding = true;
        bind_stage(enc, regs, vs, true, colors, captureDraw ? &capturedBindings->bindings : nullptr,
                   g_memo_view ? preSurf[0] : nullptr, g_memo_view ? preValid[0] : nullptr);
        bind_stage(enc, regs, ps, false, colors, captureDraw ? &capturedBindings->bindings : nullptr,
                   g_memo_view ? preSurf[1] : nullptr, g_memo_view ? preValid[1] : nullptr);
        R.binding = false;
    }
    }
    rprof::mark(rprof::kUniforms);

    static uint64_t drawInFrame = 0, lastFrame = 0;
    if (lastFrame != R.frame) { lastFrame = R.frame; drawInFrame = 0; }
    uint64_t thisDraw = drawInFrame++;
    DLOG("[draw]   #%llu", (unsigned long long)thisDraw);
    DLOG("[draw]   -> target %ux%u fmt %lu depth %d (slice %u of %u) vp %.0f,%.0f %.0fx%.0f", w, h,
         colors[0] ? (unsigned long)colors[0]->fmt.pixel : 0, depth != nullptr, depthSlice, depth ? depth->slices : 0, vp.originX,
         vp.originY, vp.width, vp.height);
    if (directIndex) {
        [enc drawIndexedPrimitives:ptype
                        indexCount:directIndexCount
                         indexType:directIndexType
                       indexBuffer:directIndexBuffer
                 indexBufferOffset:directIndexOffset
                     instanceCount:instances
                        baseVertex:baseVertex
                      baseInstance:0];
    } else if (indices.empty()) {
        [enc drawPrimitives:ptype vertexStart:baseVertex vertexCount:count instanceCount:instances];
    } else {
        rprof::UploadKind uploads(rprof::kUpIndex);
        Upload u = upload(indices.data(), (uint32_t)(indices.size() * 4));
        [enc drawIndexedPrimitives:ptype
                        indexCount:indices.size()
                         indexType:MTLIndexTypeUInt32
                       indexBuffer:u.buf
                 indexBufferOffset:u.offset
                     instanceCount:instances
                        baseVertex:baseVertex
                      baseInstance:0];
    }
    if (backdropReplay) {
        backdropEncoded = true;
        return; // private replay never changes game target history, AO or debug captures
    }
    for (int i = 0; i < 8; i++)
        if (colors[i] && regs[mmCB_COLOR0_BASE + i]) g_target_drawn[regs[mmCB_COLOR0_BASE + i]].drawn(R.frame);
    if (depth && regs[mmDB_DEPTH_BASE]) g_target_drawn[regs[mmDB_DEPTH_BASE]].drawn(R.frame);
    if (bgOn) {  // Shader compile Fast: which targets are redrawn regularly
        for (int i = 0; i < 8; i++)
            if (writesColor(i)) bgshaders::tracker().drawn(colors[i]->addr, R.frame);
        if (writesDepth) bgshaders::tracker().drawn(depth->addr, R.frame);
    }
    if (samplesSky) {
        clouds_after_sky_composite(enc, regs, vp, depth != nullptr, get_depth_state(regs, depth != nullptr), ensure_pass);
        reset_enc_cache(R.enc);
    }
    // debug: WWHD_DUMP_DRAWS=frame:i,j,k dumps color target 0 after those draws
    static uint64_t dumpFrame = ~0ull;
    static std::set<uint64_t> dumpDraws = [] {
        std::set<uint64_t> d;
        if (const char* e = getenv("WWHD_DUMP_DRAWS")) {
            char* p;
            dumpFrame = strtoull(e, &p, 10);
            while (*p == ':' || *p == ',') { p++; d.insert(strtoull(p, &p, 10)); }
        }
        return d;
    }();
    // debug: WWHD_TRACE_PS=addr[:first-last] logs one compact line per matching draw (cheap enough to keep timing)
    static uint32_t tracePS = 0;
    static uint64_t traceFrom = 0, traceTo = ~0ull;
    static bool traceInit = [] {
        if (const char* e = getenv("WWHD_TRACE_PS")) {
            char* p;
            tracePS = (uint32_t)strtoul(e, &p, 16);
            if (*p == ':') { traceFrom = strtoull(p + 1, &p, 10); traceTo = *p == '-' ? strtoull(p + 1, nullptr, 10) : traceFrom; }
        }
        return true;
    }();
    if ((tracePS && R.frame >= traceFrom && R.frame <= traceTo && (regs[mmSQ_PGM_START_PS] << 8) == tracePS) ||
        (capturing() && count <= 6)) {
        uint32_t vb = regs[mmSQ_VTX_ATTRIBUTE_BLOCK_START];
        uint32_t stride = (regs[mmSQ_VTX_ATTRIBUTE_BLOCK_START + 2] >> 11) & 0xFFFF;
        char line[4096];
        int n = snprintf(line, sizeof line, "[trace] f%llu #%llu tex %08X vb %08X v0 %.1f,%.1f v1 %.1f,%.1f v2 %.1f,%.1f v3 %.1f,%.1f |",
                         (unsigned long long)R.frame, (unsigned long long)thisDraw, regs[REGADDR::SQ_TEX_RESOURCE_WORD0_N_PS + 2] << 8, vb,
                         bitsf_(ld32(vb)), bitsf_(ld32(vb + 4)), bitsf_(ld32(vb + stride)), bitsf_(ld32(vb + stride + 4)),
                         bitsf_(ld32(vb + 2 * stride)), bitsf_(ld32(vb + 2 * stride + 4)), bitsf_(ld32(vb + 3 * stride)),
                         bitsf_(ld32(vb + 3 * stride + 4)));
        int k = 0;
        for (auto& e : vs->dec->list_remappedUniformEntries_register) {
            if (k++ >= 4) break;
            const float* f = (const float*)&regs[mmSQ_ALU_CONSTANT0_0 + 0x400 + e.indexOffset / 4];
            n += snprintf(line + n, sizeof line - n, " r%X(%.3f %.3f %.3f %.3f)", e.indexOffset, f[0], f[1], f[2], f[3]);
        }
        for (auto& g : vs->dec->list_remappedUniformEntries_bufferGroups) {
            uint32_t addr = regs[mmSQ_VTX_UNIFORM_BLOCK_START + g.kcacheBankIdOffset / 4];
            for (auto& e : g.entries) {
                if (k++ >= 4) break;
                const float* f = (const float*)mem::ptr(addr + e.indexOffset);
                n += snprintf(line + n, sizeof line - n, " u%08X+%X(%.3f %.3f %.3f %.3f)", addr, e.indexOffset, f[0], f[1], f[2], f[3]);
            }
        }
        // pixel shader remapped uniforms (index: value) too
        n += snprintf(line + n, sizeof line - n, " | PS:");
        for (auto& e : ps->dec->list_remappedUniformEntries_register) {
            if (n > (int)sizeof line - 80) break;
            const float* f = (const float*)&regs[mmSQ_ALU_CONSTANT0_0 + e.indexOffset / 4];
            n += snprintf(line + n, sizeof line - n, " [%u]%.3f,%.3f,%.3f,%.3f", e.mappedIndexOffset / 16, f[0], f[1], f[2], f[3]);
        }
        for (auto& g : ps->dec->list_remappedUniformEntries_bufferGroups) {
            uint32_t addr = regs[mmSQ_PS_UNIFORM_BLOCK_START + g.kcacheBankIdOffset / 4];
            for (auto& e : g.entries) {
                if (n > (int)sizeof line - 80) break;
                const float* f = (const float*)mem::ptr(addr + e.indexOffset);
                n += snprintf(line + n, sizeof line - n, " [%u]%.4f,%.4f,%.4f,%.4f", e.mappedIndexOffset / 16, f[0], f[1], f[2], f[3]);
            }
        }
        if (capturing()) dlog("%s", line); else LOG("%s", line);
    }
    static uint32_t dumpPS = getenv("WWHD_DUMP_PS") ? (uint32_t)strtoul(getenv("WWHD_DUMP_PS"), nullptr, 16) : 0;
    bool psMatch = dumpPS && log_this_frame() && (regs[mmSQ_PGM_START_PS] << 8) == dumpPS;
    if (psMatch) {
        uint32_t vb = regs[mmSQ_VTX_ATTRIBUTE_BLOCK_START];
        uint32_t stride = (regs[mmSQ_VTX_ATTRIBUTE_BLOCK_START + 2] >> 11) & 0xFFFF;
        LOG("[dbg] vb %08X stride %u: (%f %f %f) (%f %f %f) (%f %f %f)", vb, stride, bitsf_(ld32(vb)), bitsf_(ld32(vb + 4)),
            bitsf_(ld32(vb + 8)), bitsf_(ld32(vb + stride)), bitsf_(ld32(vb + stride + 4)), bitsf_(ld32(vb + stride + 8)),
            bitsf_(ld32(vb + 2 * stride)), bitsf_(ld32(vb + 2 * stride + 4)), bitsf_(ld32(vb + 2 * stride + 8)));
        bool dx9 = regs[REGADDR::SQ_CONFIG] & 1;
        LOG("[dbg] dx9consts=%d cull=%08X remapped entries reg=%zu bufgroups=%zu idx %u@%08X first idx %u %u %u", dx9,
            regs[REGADDR::PA_SU_SC_MODE_CNTL], vs->dec->list_remappedUniformEntries_register.size(),
            vs->dec->list_remappedUniformEntries_bufferGroups.size(), indexType, indexAddr, ld16(indexAddr), ld16(indexAddr + 2), ld16(indexAddr + 4));
        for (auto& g : vs->dec->list_remappedUniformEntries_bufferGroups) {
            uint32_t addr = regs[mmSQ_VTX_UNIFORM_BLOCK_START + g.kcacheBankIdOffset / 4];
            for (auto& e : g.entries) {
                const float* f = (const float*)mem::ptr(addr + e.indexOffset);
                LOG("[dbg]   ubo %08X+%X: %f %f %f %f", addr, e.indexOffset, f[0], f[1], f[2], f[3]);
            }
        }
        for (auto& e : vs->dec->list_remappedUniformEntries_register) {
            const float* f = (const float*)&regs[mmSQ_ALU_CONSTANT0_0 + 0x400 + e.indexOffset / 4];
            LOG("[dbg]   reg +%X: %f %f %f %f", e.indexOffset, f[0], f[1], f[2], f[3]);
        }
        void dump_texture(id<MTLTexture>, const char*, bool, bool);
        char name[64];
        snprintf(name, sizeof name, "ps_%08X_%llu.png", dumpPS, (unsigned long long)thisDraw);
        for (auto* c : colors) if (c) { dump_texture(c->tex, name, false, false); break; }
    }
    if (capturing() && count <= 6 && colors[0]) {  // full-screen pass
        void dump_texture(id<MTLTexture>, const char*, bool, bool);
        char name[160];
        snprintf(name, sizeof name, "%s/draw_%04llu_PS%08X_CB%08X.png", g_capture_dir.c_str(), (unsigned long long)thisDraw,
                 regs[mmSQ_PGM_START_PS] << 8, regs[mmCB_COLOR0_BASE]);
        dump_texture(colors[0]->tex, name, false, false);
    }
    if (R.frame == dumpFrame && dumpDraws.count(thisDraw)) {
        void dump_texture(id<MTLTexture>, const char*, bool, bool);
        char name[64];
        snprintf(name, sizeof name, "draw_%llu_%llu.png", (unsigned long long)R.frame, (unsigned long long)thisDraw);
        for (auto* c : colors) if (c) { dump_texture(c->tex, name, false, false); break; }
        if (depth) {
            snprintf(name, sizeof name, "draw_%llu_%llu_depth.png", (unsigned long long)R.frame, (unsigned long long)thisDraw);
            dump_texture(depth->tex, name, false, false);
        }
    }
    if (g_hires_redraw) { g_hires_frame = R.frame; return; }  // the private copy is ready for the occlusion pass
    if (ao_hires_enabled() && colors[0] && ps->kind == gfx::ProgramKind::DepthDownsample) {
        g_hires_redraw = true;
        draw(regs, prim, count, indexType, indexAddr, baseVertex, instances);
        g_hires_redraw = false;
    }
    if (captureDraw) {
        ++backdropFinished;
        const unsigned coverage = capture_coverage(regs);
        backdrop_trace("draw",(uint64_t(mask)<<32)|coverage,
            (uint64_t(regs[REGADDR::DB_DEPTH_CONTROL])<<32)|regs[REGADDR::CB_TARGET_MASK],
            colors[0]?metal_backdrop_source_key(colors[0]->tex):0);
        backdrop_trace("blend",regs[REGADDR::CB_COLOR_CONTROL],regs[REGADDR::CB_BLEND0_CONTROL],
            (uint64_t(colorSlices[0])<<32)|uint32_t(cloud_proto::g_active_seq));
        // Not a GamePad picture: no clear, no replay, no capture texture (the first
        // scan of a new target uses the edge-colour fallback for that presentation).
        if (colors[0] && !backdrop_gamepad_target(colors[0]->tex)) backdropForeign = backdropFailed = true;
        else if (!colors[0] || mask != 1 || colorSlices[0] || cloud_proto::g_active_seq || !coverage ||
            !prepare_backdrop(colors[0], coverage)) backdropFailed = true;
        if (!backdropFailed) {
            backdropReplay = true; backdropEncoded = false;
            backdropBindings = &*capturedBindings;
            draw(regs, prim, count, indexType, indexAddr, baseVertex, instances);
            backdropBindings = nullptr; backdropReplay = false;
            backdrop_trace("replay",backdropEncoded,backdropFailed);
            if (!backdropEncoded) backdropFailed = true;
            // Replayed bindings/RTs never leak into the next ordinary draw.
            end_encoder();
        }
    }

}

// ---------------------------------------------------------------- shader head start hooks (shader_headstart.mm)
// Translate one program from a head-start record: regs hold its state, with the program (and the
// fetch shader) already placed in guest memory. Not recorded into the user cache. compileNow starts
// the Metal compile right away instead of deferring it to first use.
bool headstart_translate(const uint32_t* regs, bool vertex, bool compileNow, uint64_t* sharedKey, uint64_t* wideKey) {
    bool replaying = g_cache_replaying, defer = g_defer_compiles;
    g_cache_replaying = true;
    g_defer_compiles = !compileNow;
    uint64_t fsKey = 0;
    LatteFetchShader* fs = vertex ? get_fetch_shader(regs, &fsKey) : nullptr;
    Shader* s = (!vertex || fs) ? get_shader_uncached(regs, vertex, fs, fsKey) : nullptr;
    if (s && compileNow) compile_deferred(s);
    if (sharedKey) *sharedKey = s ? s->key : 0;  // the shader this state shares (its first state's wide key)
    if (wideKey && (!vertex || fs)) {  // this state's own wide key (pipeline recipes name shaders by it)
        const uint32_t start = vertex ? mmSQ_PGM_START_VS : mmSQ_PGM_START_PS;
        const uint64_t base = program_hash(regs[start] << 8, regs[start + 1] << 3) ^ (vertex ? 0x1111 : 0x2222);
        *wideKey = wide_key(regs, vertex, base, fsKey);
    }
    g_cache_replaying = replaying;
    g_defer_compiles = defer;
    return s && s->state != CS_FAILED;
}

// Metal compiles (shaders and pipelines) that haven't finished yet
size_t headstart_compiling() { return std::max(0, g_compiles_in_flight.load()); }
// Called after the in-flight count reaches zero: callbacks have published every
// final state before decrementing it, so setup can report actual compile failures.
size_t headstart_failures() {
    size_t failed = 0;
    std::unordered_set<const Shader*> seen;  // g_shaders maps several wide keys to a shared shader
    for (const auto& [key, shader] : g_shaders)
        if (seen.insert(shader).second) failed += shader->state.load(std::memory_order_acquire) == CS_FAILED;
    for (const auto& [key, pipeline] : g_pipelines) failed += pipeline->status.load(std::memory_order_acquire) == CS_FAILED;
    return failed;
}
// distinct shaders (translations) and pipelines the Metal renderer holds
void headstart_counts(size_t& shaders, size_t& pipelines) {
    std::unordered_set<const Shader*> seen;
    for (const auto& [key, shader] : g_shaders) seen.insert(shader);
    shaders = seen.size();
    pipelines = g_pipelines.size();
}


// queue a head-start pipeline recipe (a raw kRecPipeline record); built like the user cache's, once
// its shaders are compiled
bool headstart_queue_pipeline(const uint8_t* raw, size_t size) {
    if (size != sizeof(PipelineRecipe)) return false;
    PipelineRecipe r;
    memcpy(&r, raw, size);
    if (g_known_pipelines.insert(hash_bytes(raw, size)).second) g_pending_pipelines.push_back(r);
    return true;
}

// `--warm-shaders`: build the queued pipelines whose shaders are compiled, keeping at most
// maxInFlight compiles running. Returns the number still queued (waiting for their shaders).
size_t headstart_build_pipelines(int maxInFlight, size_t& built, size_t& dropped) {
    build_pending_pipelines(INT_MAX, maxInFlight);
    built = g_recipes_built;
    dropped = g_recipes_dropped;
    return g_pending_pipelines.size();
}

// `wwhd --warm-shaders` with WWHD_SHADERLIB_SOURCES, after the warm: the live cache's shaders too (recorded in
// play and by setup's model sweep; most of the game's), so the library holds what a launch replays. Returns
// false if no source was written.
bool shaderlib_export_finish() {
    if (!g_shaderlib_sources) return true;
    cache_load_once();  // the live cache's shaders, translated: their sources written too
    LOG("[warm] shader library: %zu sources written to %s", g_shaderlib_sources_written, g_shaderlib_sources);
    return g_shaderlib_sources_written > 0;
}

}  // namespace gfx
