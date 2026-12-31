#include "vertex_cpu_policy.h"
#include "../stereo_projection.h"
#include "../stereo.h"
#include "atomic_temporary.h"
// Real Latte microcode -> Cemu GLSL -> SPIR-V for the Vulkan backend.
#include "shaders.h"
#include "clip_emulation.h"
#include "spirv_precision.h"
#include "pipeline_identity.h"
#include "shader_compiler.h"
#include "shader_translation.h"
#include "shader_binary.h"
#include "shader_disk_cache.h"
#include "worker_metrics.h"
#include "backend.h"
#include "vertex_formats.h"
#include "vertex_format_shader.h"
#include "headstart.h"
#include "stutter_trace.h"
#include "mods/cemu_pack.h"
#include "mods/shader_interface.h"
#ifdef WWHD_NATIVE_DRAW
#include "api.h"
#include "gx2/native_draw.h"
#endif
#include "graphic_pack_hash.h"
#include "gfx/area_sample.h"
#include "gfx/sampler_lod_bias.h"
#include "gfx/sharp_text.h"
#include "gfx/renderer.h"
#include "gfx/shader_linkage.h"
#include "render_objects.h"
#include "exact_state_memo.h"
#include "program_hash_cache.h"
#include "write_watch.h"
#include "render_prof.h"
#include "gx2/gx2_cmd.h"
#include "Cafe/HW/Latte/Core/FetchShader.h"
#ifdef WWHD_DECOMP_FAST
#include "../../cheapib/cheapib.h"  // cheapib b1: sources of the packed support uniforms
#endif
#include "Cafe/HW/Latte/Core/LatteShader.h"
#include "Cafe/HW/Latte/ISA/RegDefines.h"
#include "Cafe/HW/Latte/LegacyShaderDecompiler/LattePSInputDefault.h"
#include "Cafe/HW/Latte/Renderer/Vulkan/VulkanRenderer.h"
#include "gx2/gx2.h"
#include "gx2/gx2_regs.h"
#include "ppc.h"
#include "util/helpers/StringBuf.h"
#include <memory>
#include <regex>
#include "../draw_batch.h"
#include <filesystem>
#include <glslang/build_info.h>
#include "platform/host.h"
#include "gfx/vulkan/draw_thread_locks.h"
#include <array>
#include <algorithm>
#include <chrono>
#include <mutex>
#include <future>
#include <thread>
#include <unordered_map>
#include <unordered_set>

LatteDecompilerShader* FinishDecompiledShader(LatteDecompilerOutput_t& output);
LatteFetchShader* LatteShaderRecompiler_createFetchShader(LatteFetchShader::CacheHash hash,
    uint32* regs, uint32* code, uint32 size);

void log_msg(const char* fmt, ...);  // runtime.h (not included here: the Cemu headers)
extern "C" uint64_t g_vk_vs_shader_gen;
extern "C" uint64_t g_vk_ps_shader_gen;
namespace gfxvk::vk {
using Latte::REGADDR;
// Only this detached CPU result is shared with pipeline workers. Shader objects,
// cache maps, counters and disk-cache publication stay on the render thread.
bool shader_binary_ready(const std::shared_ptr<ShaderBinary>& binary) {
    return !binary || binary->ready();
}
std::vector<uint32_t> shader_binary_words(const std::shared_ptr<ShaderBinary>& binary) {
    if (!binary) throw std::runtime_error("missing shader binary prerequisite");
    auto result = binary->get();
    if (result.words.empty() || !result.error.empty())
        throw std::runtime_error(result.error.empty() ? "shader compilation produced no SPIR-V" : result.error);
    return std::move(result.words);
}
std::vector<uint32_t> shader_binary_words_exact(const std::shared_ptr<ShaderBinary>& binary, uint64_t frame) {
    std::exception_ptr presentationError;
    while (!shader_binary_ready(binary)) {
        if (frame != ~uint64_t{0} && !presentationError) try {
            begin_pipeline_pending_frame();
            present_completed_frame_while_pipeline_pending();
        } catch (...) { presentationError = std::current_exception(); }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    auto words = shader_binary_words(binary);
    if (presentationError) std::rethrow_exception(presentationError);
    return words;
}
namespace {
std::unordered_map<uint64_t, std::unique_ptr<Shader>> shaders;
std::unordered_map<uint64_t, LatteFetchShader*> fetchShaders;
// program bytes hashed again only after a write to them (program_hash_cache.h)
struct ProgramWatch {
    static bool active() { return wwatch::active(); }
    static uint64_t arm(uint32_t a, uint32_t n) { return wwatch::arm(a, n); }
    static bool written_since(uint32_t a, uint32_t n, uint64_t stamp) { return wwatch::written_since(a, n, stamp); }
    static uint64_t write_seq() { return wwatch::fault_seq(); }
};
ProgramHashCache<ProgramWatch> programHashes;
struct LastShader {
    const uint32_t* regs = nullptr;
    LatteFetchShader* fetch = nullptr;
    uint64_t frame = 0, generation = 0, fsKey = 0, variantKey = 0;
    uint32_t primitive = 0, vsOutputMask = 0;
    bool clip = false;  // translate's clipping variant (clipAllowed)
    bool shadowTwin = false;
    bool fracGrid = false;
    Shader* shader = nullptr;
    uint32_t fullShadow = 0;
};
LastShader lastShaders[2];
struct StageCacheEntry {
    uint64_t frame = ~uint64_t{0};
    uint64_t stageGen = 0;
    uint64_t fsKey = 0;
    uint64_t salt = 0;
    uint64_t variantKey = 0;
    const LatteFetchShader* fetch = nullptr;
    uint32_t address = 0;
    uint32_t size = 0;
    uint32_t extra = 0;       // VS: unused; PS: alphaBits
    uint32_t primitive = 0;   // VGT_PRIMITIVE_TYPE & 0x3F (written directly by draw())
    uint32_t vsOutputMask = 0;  // PS only (0xFFFFFFFF when unlinked)
    uint32_t fullShadow = 0;
    bool clip = false;
    bool shadowTwin = false;
    bool fracGrid = false;
    Shader* shader = nullptr;
};
std::array<StageCacheEntry, 256> stageFront[2]{};
struct LastFetch {
    uint64_t frame = ~uint64_t{0}, key = 0;
    uint32_t address = 0, size = 0, count = 0;
    bool compact = false;
    LatteFetchShader* fetch = nullptr;
};
std::array<LastFetch, 512> fetchFront{};
bool fetchFrontDirty = false;
ShaderStats stats;
ExactStateMemo<3 + GPU7_PS_MAX_INPUTS + 32 + 4> stateMemo;  // linkage words (gather_linkage)
// Same full-byte word mixer used by the working Metal backend. memcpy keeps
// unaligned microcode/state safe; the tail still includes every remaining byte.
uint64_t hash_bytes(const void* bytes, size_t size, uint64_t hash = 0x9E3779B97F4A7C15ull) {
    const auto* p = static_cast<const uint8_t*>(bytes);
    size_t i=0;
    for (; i+8<=size; i+=8) {
        uint64_t word;
        memcpy(&word,p+i,8);
        hash=(hash^word)*0xFF51AFD7ED558CCDull;
        hash^=hash>>32;
    }
    for (; i<size; ++i) hash=(hash^p[i])*0x100000001B3ull;
    return hash^(hash>>29);
}
// Disk entries keep SPIR-V and the final GLSL's identity (hash + length), not
// the text (shader_disk_cache.h). Translator changes produce different GLSL and
// therefore a different key and identity.
// Bump this compile recipe whenever compilation options/defaults change.
constexpr char cacheRecipe[] = "WWVKSC02:glsl450:vk1.1:spv1.3:noopt:resources1:strictmul1:finite1:"
    GLSLANG_VERSION_FLAVOR;
constexpr size_t maxCacheBytes = diskcache::kMaxBytes;
constexpr size_t maxSourceBytes = diskcache::kMaxSourceBytes;
constexpr size_t maxCacheEntries = diskcache::kMaxEntries;
using DiskShader = diskcache::Entry;
std::unordered_map<uint64_t, DiskShader> diskShaders;
diskcache::WordPool diskWords;  // one copy of each distinct module among diskShaders
std::string diskPath;
bool diskInitialized = false, diskDirty = false;
uint64_t diskChangedFrame = 0, diskAttemptFrame = 0, diskRevision = 0;
size_t diskBytes = diskcache::kHeaderBytes;
uint64_t cache_checksum(const uint8_t* p, size_t n) { return diskcache::checksum(p, n); }
uint64_t cache_fingerprint() {
    return cache_checksum(reinterpret_cast<const uint8_t*>(cacheRecipe),sizeof(cacheRecipe)) ^
        (uint64_t(GLSLANG_VERSION_MAJOR)<<48) ^ (uint64_t(GLSLANG_VERSION_MINOR)<<32) ^
        (uint64_t(GLSLANG_VERSION_PATCH)<<16);
}
uint64_t source_cache_key(const std::string& text, bool vertex) {
    return cache_checksum(reinterpret_cast<const uint8_t*>(text.data()), text.size()) ^
        cache_fingerprint() ^ (vertex ? 0x9E3779B97F4A7C15ull : 0xD1B54A32D192ED03ull);
}
void initialize_disk_cache() {
    if(diskInitialized) return;
    diskInitialized=true;
    auto start=std::chrono::steady_clock::now();
    try {
        const auto overrideStorage=path_environment_utf8("WWHD_VK_SHADER_CACHE");
        const auto generalStorage=path_environment_utf8("WWHD_SHADER_CACHE");
        const char* overridePath=overrideStorage ? overrideStorage->c_str() : nullptr;
        const char* general=generalStorage ? generalStorage->c_str() : nullptr;
        if((overridePath && !strcmp(overridePath,"0")) ||
           (!overridePath && general && !strcmp(general,"0"))) return;
        std::string dir=overridePath ? overridePath : host::config_dir()+"/shadercache/vulkan-shaders";
        if(dir.empty()) return;
        diskPath=dir+"/spirv.bin";
        std::error_code ec;
        auto length=std::filesystem::file_size(std::filesystem::u8path(diskPath),ec);
        if(ec || length<40 || length>maxCacheBytes) return;
        std::vector<uint8_t> bytes(static_cast<size_t>(length));
        FILE* file=open_utf8_file(diskPath,"rb");
        if(!file) return;
        bool read=fread(bytes.data(),1,bytes.size(),file)==bytes.size() && fgetc(file)==EOF && !ferror(file);
        fclose(file);
        if(read) {
            const auto decoded=diskcache::decode(bytes,cache_fingerprint(),diskShaders,&diskWords);
            if(decoded.ok) {
                ++stats.diskLoads; diskBytes=decoded.bytes;
                // An older file (with GLSL text) is rewritten smaller at the next checkpoint.
                if(decoded.legacy) { ++diskRevision; diskDirty=true; diskChangedFrame=0; }
            }
        }
    } catch(...) { diskShaders.clear(); }
    stats.diskLoadNs+=std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now()-start).count();
}

uint64_t program_hash(uint32_t address, uint32_t size, uint64_t frame) {
    // Include size: the same address can refer to different program ranges. Hashed again on a new
    // frame only if the program's pages were written (WWHD_VK_PROGRAM_HASH_WATCH=0: every frame).
    static const bool watch = [] {
        const char* e = std::getenv("WWHD_VK_PROGRAM_HASH_WATCH");
        return !e || std::strcmp(e, "0") != 0;
    }();
    static const bool verify = std::getenv("WWHD_VK_PROGRAM_HASH_VERIFY") != nullptr;
    programHashes.watchEnabled = watch;
    programHashes.verify = verify;
    static const bool report = std::getenv("WWHD_VK_STATS") || std::getenv("WWHD_VK_CPU_ONLY_STATS");
    static uint64_t reportedFrame = 0;
    if (report && frame != ~uint64_t{0} && frame >= reportedFrame + 600) {
        const auto& st = programHashes.stats;
        if (reportedFrame)
            ::log_msg("[vulkan program hash] %zu programs; lookups %llu, hashed %llu (every frame while written: %llu), "
                      "unchanged by write watch %llu, same frame %llu; became dynamic %llu; verified %llu, mismatches %llu; hashed %.1f MiB, skipped %.1f MiB",
                      programHashes.size(), (unsigned long long)st.lookups, (unsigned long long)st.hashes,
                      (unsigned long long)st.dynamicHashes, (unsigned long long)st.watchedHits,
                      (unsigned long long)st.frameHits, (unsigned long long)st.becameDynamic,
                      (unsigned long long)st.verified, (unsigned long long)st.mismatches,
                      st.hashedBytes / 1048576.0, st.skippedBytes / 1048576.0);
        reportedFrame = frame;
    }
    return programHashes.get(address, size, frame, [&] { return hash_bytes(ppc_ptr(address), size); });
}
// Shader keys (two levels, as Cemu's LatteShader.cpp base and auxiliary hashes, but exact about
// what our GLSL path reads; docs/vulkan.md, "Shader keys"):
// - linkage: the program, the fetch shader and the registers the decompiler reads for every
//   program of the stage: for vertex shaders the input location each fetch attribute resolves to
//   (not the 32 raw SQ_VTX_SEMANTIC words), viewport-transform/half-Z/points/streamout; for pixel
//   shaders the PS input table, output mask, alpha test and front-face import;
// - variant: per used texture unit its dimension and integer format; for vertex shaders, per
//   exported parameter, its semantic id and the PS input it resolves to (location, flat,
//   noperspective) instead of the whole PS input table and SPI_VS_OUT_ID; streamout strides of
//   buffers it writes; for pixel shaders, the inputs the draw's vertex shader does not feed and
//   their DEFAULT_VAL (ps_link: those inputs are constants in the translation). The units and
//   exports come from the program, so they are known once its first variant has been translated.
// Render-target formats, buffer addresses, samplers and units the program does not sample are not
// read by the GLSL translation (the Metal-only render-target-texture check is the one that does)
// and are not in the key; the pipeline key has the attachment formats.
constexpr size_t kLinkageWords = ::gfx::kShaderLinkageWords;
// Depth clamp where the device has none (Mali-G52 and other GPUs without the depthClamp feature, or
// WWHD_VK_FORCE_DEPTH_CLAMP_EMULATION=1): the game draws its shadow maps with far-plane clipping off
// (PA_CL_CLIP_CNTL ZCLIP_FAR_DISABLE, which the pipeline turns into depth clamp), so casters in front
// of a shadow cascade's near plane still land in the map at its nearest depth. Without the feature
// the pipeline cannot clamp; the vertex shader is translated in a variant that clamps the position's
// depth at the near plane, per vertex: exact for casters wholly in front of it, a triangle crossing
// the plane comes out a little too deep (at worst a little less shadow). The far plane still clips:
// nothing beyond it shadows anything in range, and big ground triangles clamped there per vertex
// came out too near. The variant is part of the shader key (gather_linkage flag 64), so the shader
// caches keep both. Approach from the GreenNaugahyde Android fork (v0.9.5, issue #45 there).
bool depth_clamp_variant_wanted(const uint32_t* regs) {
    return !R.enabledFeatures.depthClamp && (regs[REGADDR::PA_CL_CLIP_CNTL] & (1u << 27));  // ZCLIP_FAR_DISABLE
}
// the vertex shader variant: SET_POSITION (the Vulkan define of the decompiler's header) clamps z
bool clamp_position_depth(std::string& glsl) {
    static const std::string def = "#define SET_POSITION(_v) ";
    const size_t d = glsl.find(def);
    const size_t eol = d == std::string::npos ? d : glsl.find_first_of("\r\n", d);
    if (eol == std::string::npos) return false;
    glsl.insert(eol, "; if (gl_Position.w > 0.0) gl_Position.z = max(gl_Position.z, 0.0)");
    return true;
}
// Depth clipping in shaders (panvk, R.clipEmulation). Mali has no geometric clipper: panvk clips
// depth by culling each fragment whose depth leaves [0,1]. Depth that is interpolated in screen space
// drifts past 1.0 on far-plane geometry whose triangles pass beside or behind the camera (the title
// screen's cloud band, z = w - 0.0002), and pieces are culled along straight edges, flickering with
// the camera. Depth clamp avoids that cull but also lets through what only it removes: the game draws
// primitives on the camera plane (w = 0; at sea near Outset a quad that then fills the 16:9 picture).
// So pipelines without depth writes clamp depth, and their shaders clip instead: the vertex shader
// passes (z, w - z, w) of the Vulkan clip position, interpolated perspective-correctly like the point
// on the triangle, and the pixel shader discards outside 0 <= z <= w (and NaN, as at w = 0). Depth
// writes stay with the hardware so opaque geometry keeps the early depth test; draws the game itself
// clamps or doesn't near-clip (PA_CL_CLIP_CNTL ZCLIP_FAR/NEAR_DISABLE) are unchanged. The varying
// takes location 31, so draws using all 32 pixel shader inputs are left out. Shader key flag 128.
// The rewrite is clip_emulation::rewrite. A stage it can't change (a graphics-pack shader without the
// decompiler's SET_POSITION) keeps its normal text, and the draw falls back to the normal path for
// both stages and its pipeline (clip_emulation::translate_stages, pair_clips).
bool clip_emulation_wanted_regs(const uint32_t* regs) {
    if (!R.clipEmulation) return false;
    using Latte::REGADDR;
    const uint32_t clip = regs[REGADDR::PA_CL_CLIP_CNTL], depth = regs[REGADDR::DB_DEPTH_CONTROL];
    return !(clip & ((1u << 26) | (1u << 27))) && !((depth & 2) && (depth & 4)) &&
           (regs[mmSPI_PS_IN_CONTROL_0] & 0x3F) < 32;
}
// clip: this translation's clipping variant (translate: clipAllowed && clip_emulation_wanted_regs)
size_t gather_linkage(const uint32_t* regs, bool vertex, const LatteFetchShader* fetch, uint32_t* out, bool clip) {
    // flag 64: the emulated depth clamp variant (depth_clamp_variant_wanted); 128: clipping in shaders
    return ::gfx::gather_shader_linkage(regs, vertex, fetch, mods::cemu::has_shaders(), out,
                                        (vertex && depth_clamp_variant_wanted(regs) ? 64u : 0u) |
                                        (clip ? 128u : 0u));
}
// What the program reads beyond the linkage, recorded from its first translation.
struct ProgramUse {
    bool known = false;
    uint8_t unitCount = 0;
    std::array<uint8_t, LATTE_NUM_MAX_TEX_UNITS> units{};
    uint32_t exports = 0;   // vertex shader parameter exports (outputParameterMask)
    bool streamout = false; // vertex shader writes a streamout buffer
    Shader* failed = nullptr;
};
std::unordered_map<uint64_t, ProgramUse> programUses;  // linkage key -> use
std::unordered_map<uint64_t, Shader*> variants;         // full key -> shader (may be shared)
// Direct-mapped front caches of the two lookups every draw makes (keys are hashes, so the low bits
// index well): a hit skips the unordered_map's bucket division and node chase. The maps' nodes keep
// their addresses: entries are only ever added.
struct UseSlot { uint64_t key; ProgramUse* use; };
struct VariantSlot { uint64_t key; Shader* shader; };
std::array<UseSlot, 1024> useFront[2]{};
std::array<VariantSlot, 2048> variantFront[2]{};
ProgramUse& program_use(uint64_t linkage, bool vertex) {
    auto& table = useFront[vertex ? 0 : 1];
    auto& slot = table[linkage & (table.size() - 1)];
    if (slot.use && slot.key == linkage) return *slot.use;
    ProgramUse& use = programUses[linkage];
    slot = {linkage, &use};
    return use;
}
Shader* find_variant(uint64_t key, bool vertex) {
    auto& table = variantFront[vertex ? 0 : 1];
    auto& slot = table[key & (table.size() - 1)];
    if (slot.shader && slot.key == key) return slot.shader;
    auto it = variants.find(key);
    if (it == variants.end()) return nullptr;
    slot = {key, it->second};
    return it->second;
}
std::unordered_multimap<uint64_t, Shader*> shadersByOutput;
std::unordered_multimap<uint64_t, Shader*> shadersByModule;  // SPIR-V + resource mapping
// A pixel shader translated for the draw's vertex shader: the semantic ids that vertex shader
// exports (its output parameters through SPI_VS_OUT_ID) and, for the key, the PS inputs none of
// them feeds. Those inputs are constants in the translation, the GPU's default value for them
// (SPI_PS_INPUT_CNTL DEFAULT_VAL, which the linkage words leave out, so the variant words have it
// for these inputs; LatteDecompilerOptions::linkPSInputsToVS): a declared input with no output
// made the Adreno driver refuse the pipeline.
struct PsLink {
    bool linked = false;
    std::bitset<256> exports;
    uint32_t unfed = 0;  // bit f: PS input f has no vertex shader output
};
// Fast lookup-only version: computes (linked, unfed) using 4 uint64_t words without touching std::bitset<256>.
inline uint32_t ps_unfed_mask(const uint32_t* regs, const Shader* vs, bool& linked) {
    if (!vs || !vs->dec) { linked = false; return 0; }
    linked = true;
    uint64_t exported[4] = {};
    uint32_t mask = vs->dec->outputParameterMask;
    while (mask) {
        const uint32_t i = uint32_t(__builtin_ctz(mask));
        mask &= mask - 1;
        const uint32_t sem = (regs[mmSPI_VS_OUT_ID_0 + (i >> 2)] >> (8 * (i & 3))) & 0xFF;
        exported[sem >> 6] |= uint64_t{1} << (sem & 63);
    }
    const uint32_t control0 = regs[mmSPI_PS_IN_CONTROL_0];
    const uint32_t inputs = std::min<uint32_t>(control0 & 0x3F, GPU7_PS_MAX_INPUTS);
    const uint32_t position = (control0 >> 8) & 1 ? (control0 >> 10) & 0x1F : 0xFFFFFFFFu;
    uint32_t unfed = 0;
    for (uint32_t f = 0; f < inputs; ++f) {
        if (f == position) continue;
        const uint32_t sem = regs[mmSPI_PS_INPUT_CNTL_0 + f] & 0xFF;
        if (!(exported[sem >> 6] & (uint64_t{1} << (sem & 63)))) unfed |= 1u << f;
    }
    return unfed;
}
PsLink ps_link(const uint32_t* regs, const Shader* vs) {
    PsLink link;
    if (!vs || !vs->dec) return link;
    link.linked = true;
    uint32_t mask = vs->dec->outputParameterMask;
    while (mask) {
        const uint32_t i = uint32_t(__builtin_ctz(mask));
        mask &= mask - 1;
        link.exports.set((regs[mmSPI_VS_OUT_ID_0 + (i >> 2)] >> (8 * (i & 3))) & 0xFF);
    }
    const uint32_t control0 = regs[mmSPI_PS_IN_CONTROL_0];
    const uint32_t inputs = std::min<uint32_t>(control0 & 0x3F, GPU7_PS_MAX_INPUTS);
    const uint32_t position = (control0 >> 8) & 1 ? (control0 >> 10) & 0x1F : 0xFFFFFFFFu;
    for (uint32_t f = 0; f < inputs; ++f)
        if (f != position && !link.exports.test(regs[mmSPI_PS_INPUT_CNTL_0 + f] & 0xFF)) link.unfed |= 1u << f;
    return link;
}
uint64_t variant_hash(const uint32_t* regs, bool vertex, const ProgramUse& use, uint64_t linkage,
                      bool linked, uint32_t unfed) {
    std::array<uint32_t, LATTE_NUM_MAX_TEX_UNITS + 32 + 4 + 1 + GPU7_PS_MAX_INPUTS> words;
    size_t count = 0;
    const uint32_t base = vertex ? REGADDR::SQ_TEX_RESOURCE_WORD0_N_VS : REGADDR::SQ_TEX_RESOURCE_WORD0_N_PS;
    for (uint32_t i = 0; i < use.unitCount; ++i) {
        const uint32_t* w = regs + base + use.units[i] * 7;
        // dimension (sampler type) and NUM_FORMAT_ALL == INT (integer sampler); analyzer.cpp
        words[count++] = (w[0] & 7) | (((w[4] >> 8) & 3) == 1 ? 8u : 0u);
    }
    if (vertex) {
        // Per exported parameter: its semantic id (SPI_VS_OUT_ID) and the PS input it lands in,
        // as _getVertexShaderOutParamSemanticId and _emitVSExports resolve it against the PS input
        // table; an export without a PS input is skipped whatever its semantic.
        if (use.exports) {
            const uint32_t control0 = regs[mmSPI_PS_IN_CONTROL_0];
            const uint32_t inputs = std::min<uint32_t>(control0 & 0x3F, GPU7_PS_MAX_INPUTS);
            const uint32_t position = (control0 >> 8) & 1 ? (control0 >> 10) & 0x1F : 0xFFFFFFFFu;
            uint8_t semSlot[256];
            std::memset(semSlot, 0xFF, sizeof(semSlot));
            for (int f = int(inputs) - 1; f >= 0; --f) {
                if (uint32_t(f) == position) continue;  // LATTE_ANALYZER_IMPORT_INDEX_SPIPOSITION never matches
                semSlot[regs[mmSPI_PS_INPUT_CNTL_0 + f] & 0xFF] = uint8_t(f);
            }
            uint32_t exports = use.exports;
            while (exports) {
                const uint32_t i = uint32_t(__builtin_ctz(exports));
                exports &= exports - 1;
                const uint32_t semantic = (regs[mmSPI_VS_OUT_ID_0 + (i >> 2)] >> (8 * (i & 3))) & 0xFF;
                const uint8_t f = semSlot[semantic];
                if (f != 0xFF) {
                    const uint32_t control = regs[mmSPI_PS_INPUT_CNTL_0 + f];
                    words[count++] = 0x80000000u | semantic | (uint32_t(f) << 8) |
                                     (control & (1u << 10) ? 1u << 16 : 0) |
                                     (control & (1u << 12) ? 1u << 17 : 0);
                } else {
                    words[count++] = 0x7FFFFFFFu;
                }
            }
        }
        if (use.streamout)
            for (uint32_t buffer = 0; buffer < 4; ++buffer)
                words[count++] = regs[mmVGT_STRMOUT_VTX_STRIDE_0 + buffer * 4];
    } else {
        // the inputs that read their default value, and that value (DEFAULT_VAL)
        words[count++] = linked ? unfed : 0xFFFFFFFFu;
        if (unfed) [[unlikely]] {
            uint32_t m = unfed;
            while (m) {
                const uint32_t f = uint32_t(__builtin_ctz(m));
                m &= m - 1;
                words[count++] = (regs[mmSPI_PS_INPUT_CNTL_0 + f] >> 8) & 3;
            }
        }
    }
    return hash_bytes(words.data(), count * sizeof(uint32_t), linkage ^ 0xC2B2AE3D27D4EB4Full);
}
uint64_t variant_hash(const uint32_t* regs, bool vertex, const ProgramUse& use, uint64_t linkage,
                      const PsLink& link) {
    return variant_hash(regs, vertex, use, linkage, link.linked, link.unfed);
}
// The key before the narrowing (all 18 units, all 54 samplers, render-target words): kept for
// the verify mode (WWHD_VK_SHADER_KEY_VERIFY), which checks that the narrow key never gives one
// shader to two of these keys that translate differently.
uint64_t legacy_state_hash(const uint32_t* regs, uint64_t hash, bool vertex, bool clip) {
    std::array<uint32_t,105+5*LATTE_NUM_MAX_TEX_UNITS> state;
    size_t count=0;
    auto append = [&](const uint32_t* words,size_t length) {
        memcpy(state.data()+count,words,length*sizeof(uint32_t));
        count+=length;
    };
    auto put = [&](uint32_t first,uint32_t length) { append(regs+first,length); };
    put(mmSQ_VTX_SEMANTIC_0, 32);
    put(mmSPI_VS_OUT_ID_0, 10);
    put(mmSPI_VS_OUT_CONFIG, 1); put(mmPA_CL_VS_OUT_CNTL, 1);
    put(mmSPI_PS_IN_CONTROL_0, 2); put(mmSPI_PS_INPUT_CNTL_0, 32);
    uint32_t primitiveState[] = {regs[REGADDR::VGT_PRIMITIVE_TYPE] & 0x3F,
        regs[mmSPI_INTERP_CONTROL_0] & (1u << 1), regs[mmVGT_STRMOUT_EN]};
    append(primitiveState,3);
    if (regs[mmVGT_STRMOUT_EN])
        for (uint32_t buffer = 0; buffer < 4; ++buffer)
            put(mmVGT_STRMOUT_VTX_STRIDE_0 + buffer * 4, 1);
    put(REGADDR::VGT_GS_MODE, 1); put(REGADDR::SQ_CONFIG, 1); put(mmCB_SHADER_MASK, 1);
    put(mmCB_SHADER_CONTROL, 1); put(mmDB_SHADER_CONTROL, 1);
    put(mmSPI_INPUT_Z, 1); put(REGADDR::SX_ALPHA_TEST_CONTROL, 1);
    uint32_t transformState[] = {regs[REGADDR::PA_CL_VTE_CNTL] & 0x3F,
        (regs[REGADDR::PA_CL_CLIP_CNTL] & ((1u << 19) | (depth_clamp_variant_wanted(regs) ? 1u << 27 : 0u))) |
            (clip ? 1u << 31 : 0u),
        regs[REGADDR::DB_DEPTH_CONTROL] & 0x83};
    append(transformState,3);
    put(REGADDR::CB_COLOR_CONTROL, 1); put(REGADDR::CB_TARGET_MASK, 1);
    put(mmCB_COLOR0_INFO, 8);
    uint32_t base = vertex ? REGADDR::SQ_TEX_RESOURCE_WORD0_N_VS : REGADDR::SQ_TEX_RESOURCE_WORD0_N_PS;
    for (uint32_t t = 0; t < LATTE_NUM_MAX_TEX_UNITS; ++t) {
        const auto* w = regs + base + t * 7;
        uint32_t relevant[] = {(w[0] & 7) | (w[4] & 0x300), w[1] & 0x3F00000};
        append(relevant,2);
    }
    for (uint32_t t = 0; t < LATTE_NUM_MAX_TEX_UNITS * 3; ++t) {
        uint32_t compare = regs[REGADDR::SQ_TEX_SAMPLER_WORD0_0 + t * 3] & 0xF8000000;
        append(&compare,1);
    }
    return hash_bytes(state.data(),count*sizeof(uint32_t),hash);
}
// Shader-cache miss histogram (render_prof.h, H6 of the performance research): for each new variant
// of a program that already has variants, which of the words legacy_state_hash() covers (the key
// before the narrowing) differ from the
// nearest existing variant. Texture and sampler words are split into units/samplers this shader
// samples and ones it does not. Same words as legacy_state_hash(), fixed layout.
enum MissGroup : uint8_t {
    kMgSemantic, kMgVsOutId, kMgVsOutConfig, kMgVsOutCntl, kMgPsInControl, kMgPsInputCntl, kMgPrimitive,
    kMgPointSprite, kMgStreamout, kMgGsMode, kMgSqConfig, kMgCbShaderMask, kMgCbShaderControl,
    kMgDbShaderControl, kMgInputZ, kMgAlphaTest, kMgVteCntl, kMgClipCntl, kMgDepthControl, kMgCbColorControl,
    kMgTargetMask, kMgColorInfo, kMgTexUsed, kMgTexUnused, kMgSamplerUsed, kMgSamplerUnused, kMgFetch, kMgCount
};
const char* const missGroupNames[kMgCount] = {
    "VTX_SEMANTIC", "SPI_VS_OUT_ID", "SPI_VS_OUT_CONFIG", "PA_CL_VS_OUT_CNTL", "SPI_PS_IN_CONTROL",
    "SPI_PS_INPUT_CNTL", "primitive type", "point sprite", "streamout", "VGT_GS_MODE", "SQ_CONFIG",
    "CB_SHADER_MASK", "CB_SHADER_CONTROL", "DB_SHADER_CONTROL", "SPI_INPUT_Z", "alpha test", "PA_CL_VTE_CNTL",
    "PA_CL_CLIP_CNTL", "DB_DEPTH_CONTROL", "CB_COLOR_CONTROL", "CB_TARGET_MASK", "CB_COLOR_INFO",
    "tex words (used units)", "tex words (unused units)", "sampler compare (used)", "sampler compare (unused)",
    "fetch shader"};
void miss_words(const uint32_t* regs, bool vertex, uint64_t fsKey, std::vector<uint32_t>& words,
                std::vector<uint8_t>* groups, const LatteDecompilerShader* dec) {
    words.clear();
    if (groups) groups->clear();
    auto put = [&](uint32_t value, uint8_t group) {
        words.push_back(value);
        if (groups) groups->push_back(group);
    };
    auto range = [&](uint32_t first, uint32_t n, uint8_t group) { for (uint32_t i = 0; i < n; ++i) put(regs[first + i], group); };
    range(mmSQ_VTX_SEMANTIC_0, 32, kMgSemantic); range(mmSPI_VS_OUT_ID_0, 10, kMgVsOutId);
    range(mmSPI_VS_OUT_CONFIG, 1, kMgVsOutConfig); range(mmPA_CL_VS_OUT_CNTL, 1, kMgVsOutCntl);
    range(mmSPI_PS_IN_CONTROL_0, 2, kMgPsInControl); range(mmSPI_PS_INPUT_CNTL_0, 32, kMgPsInputCntl);
    put(regs[REGADDR::VGT_PRIMITIVE_TYPE] & 0x3F, kMgPrimitive);
    put(regs[mmSPI_INTERP_CONTROL_0] & (1u << 1), kMgPointSprite);
    put(regs[mmVGT_STRMOUT_EN], kMgStreamout);
    for (uint32_t b = 0; b < 4; ++b) put(regs[mmVGT_STRMOUT_EN] ? regs[mmVGT_STRMOUT_VTX_STRIDE_0 + b * 4] : 0, kMgStreamout);
    range(REGADDR::VGT_GS_MODE, 1, kMgGsMode); range(REGADDR::SQ_CONFIG, 1, kMgSqConfig);
    range(mmCB_SHADER_MASK, 1, kMgCbShaderMask); range(mmCB_SHADER_CONTROL, 1, kMgCbShaderControl);
    range(mmDB_SHADER_CONTROL, 1, kMgDbShaderControl); range(mmSPI_INPUT_Z, 1, kMgInputZ);
    range(REGADDR::SX_ALPHA_TEST_CONTROL, 1, kMgAlphaTest);
    put(regs[REGADDR::PA_CL_VTE_CNTL] & 0x3F, kMgVteCntl);
    put(regs[REGADDR::PA_CL_CLIP_CNTL] & (1u << 19), kMgClipCntl);
    put(regs[REGADDR::DB_DEPTH_CONTROL] & 0x83, kMgDepthControl);
    range(REGADDR::CB_COLOR_CONTROL, 1, kMgCbColorControl); range(REGADDR::CB_TARGET_MASK, 1, kMgTargetMask);
    range(mmCB_COLOR0_INFO, 8, kMgColorInfo);
    std::array<bool, LATTE_NUM_MAX_TEX_UNITS> usedUnit{};
    std::array<bool, LATTE_NUM_MAX_TEX_UNITS * 3> usedSampler{};
    if (dec)
        for (int i = 0; i < dec->textureUnitListCount; ++i) {
            const uint32_t unit = dec->textureUnitList[i];
            if (unit >= LATTE_NUM_MAX_TEX_UNITS) continue;
            usedUnit[unit] = true;
            const uint32_t sampler = dec->textureUnitSamplerAssignment[unit];
            if (sampler < 18) usedSampler[(vertex ? 18 : 0) + sampler] = true;
        }
    uint32_t base = vertex ? REGADDR::SQ_TEX_RESOURCE_WORD0_N_VS : REGADDR::SQ_TEX_RESOURCE_WORD0_N_PS;
    for (uint32_t t = 0; t < LATTE_NUM_MAX_TEX_UNITS; ++t) {
        const auto* w = regs + base + t * 7;
        const uint8_t g = usedUnit[t] ? kMgTexUsed : kMgTexUnused;
        put((w[0] & 7) | (w[4] & 0x300), g);
        put(w[1] & 0x3F00000, g);
    }
    for (uint32_t t = 0; t < LATTE_NUM_MAX_TEX_UNITS * 3; ++t)
        put(regs[REGADDR::SQ_TEX_SAMPLER_WORD0_0 + t * 3] & 0xF8000000, usedSampler[t] ? kMgSamplerUsed : kMgSamplerUnused);
    put(uint32_t(fsKey), kMgFetch);
    put(uint32_t(fsKey >> 32), kMgFetch);
}
std::unordered_map<uint64_t, std::vector<std::vector<uint32_t>>> missVariants;  // program base -> variants
void record_shader_variant(const uint32_t* regs, bool vertex, uint64_t base, uint64_t fsKey,
                           const LatteDecompilerShader* dec) {
    if (!rprof::enabled()) return;
    std::vector<uint32_t> words;
    std::vector<uint8_t> groups;
    miss_words(regs, vertex, vertex ? fsKey : 0, words, &groups, dec);
    auto& variants = missVariants[base];
    const char* names[kMgCount];
    int count = 0;
    bool onlyUnused = false;
    if (!variants.empty()) {
        const std::vector<uint32_t>* nearest = nullptr;
        size_t best = SIZE_MAX;
        for (const auto& v : variants) {
            size_t d = 0;
            for (size_t i = 0; i < v.size() && i < words.size(); ++i) d += v[i] != words[i];
            if (d < best) { best = d; nearest = &v; }
        }
        std::array<bool, kMgCount> differs{};
        for (size_t i = 0; i < words.size() && i < nearest->size(); ++i)
            if ((*nearest)[i] != words[i]) differs[groups[i]] = true;
        onlyUnused = best > 0;
        for (int g = 0; g < kMgCount; ++g)
            if (differs[g]) {
                names[count++] = missGroupNames[g];
                if (g != kMgTexUnused && g != kMgSamplerUnused) onlyUnused = false;
            }
        if (!count) names[count++] = "none (equal words)";
    }
    rprof::shader_variant(variants.empty(), onlyUnused, names, count);
    variants.push_back(std::move(words));
}
void free_decompiler(LatteDecompilerShader* shader) {
    if (!shader) return;
    delete shader->strBuf_shaderSource;
    delete shader;
}
// WWHD_VK_SHADER_KEY_VERIFY=1 checks every distinct pre-narrowing key once; N > 1 checks one in N.
uint32_t key_verify_rate() {
    static const uint32_t rate = [] {
        const char* value = getenv("WWHD_VK_SHADER_KEY_VERIFY");
        if (!value || !*value) return 0u;
        long parsed = strtol(value, nullptr, 10);
        return parsed > 0 ? uint32_t(std::min<long>(parsed, 1 << 20)) : 0u;
    }();
    return rate;
}
// Verification modes keep each shader's final GLSL text so collisions and
// key violations can be compared and shown byte for byte. Off by default:
// shaders otherwise keep only the text's identity (hash + length).
bool retain_shader_source() {
    static const bool retain = [] {
        const char* value = getenv("WWHD_VK_SHADER_SOURCE_VERIFY");
#ifdef WWHD_NATIVE_DRAW
        // native draw packets (gx2/native_draw.h): multi-draw batches check the final text for the vertex index;
        // shader-rewrite batches are rewritten from it (on by default in this build: WWHD_NATIVE_DRAW_BATCH_DEFAULT)
        if (native_draw::mdi_requested()) return true;
#ifndef WWHD_NATIVE_DRAW_BATCH_DEFAULT
#define WWHD_NATIVE_DRAW_BATCH_DEFAULT 0
#endif
        if (native_draw::packets_requested() &&
            native_draw::switch_value("WWHD_NATIVE_DRAW_BATCH", WWHD_NATIVE_DRAW_BATCH_DEFAULT) != 0)
            return true;
#endif
        // same-state draw runs (gx2/draw_runs.h, batch_draw.h): the batched variants are rewritten from it
        if (draw_batch::switch_on("WWHD_VK_BATCH_RUNS")) return true;
        return (value && !strcmp(value, "1")) || key_verify_rate() != 0;
    }();
    return retain;
}
uint64_t output_hash(const Shader& shader) {
    const uint64_t source[3]{shader.sourceId.low, shader.sourceId.high, shader.sourceId.length};
    uint64_t hash = hash_bytes(source, sizeof source, shader.vertex ? 0x5151 : 0xA2A2);
    hash = hash_bytes(&shader.mapping, sizeof shader.mapping, hash);
    hash = hash_bytes(&shader.uniforms, sizeof shader.uniforms, hash);
    return hash_bytes(&shader.descriptorRanks, sizeof shader.descriptorRanks, hash);
}
uint64_t portable_output_identity(const Shader& shader) {
    PortableShaderIdentity id(shader.vertex, uint32_t(shader.kind), shader.source_text());
    const auto& m=shader.mapping;
    id.words(m.textureUnitToBindingPoint); id.words(m.relBindingPointToRelTextureUnit);
    id.word(uint32_t(m.textureUnitBaseBindingPoint)); id.word(uint32_t(m.textureUnitCount));
    id.word(uint32_t(m.uniformVarsBufferBindingPoint)); id.words(m.uniformBuffersBindingPoint);
    id.word(uint32_t(m.tfStorageBindingPoint)); id.words(m.attributeMapping);
    id.word(uint32_t(m.setIndex)); id.word(uint32_t(m.verticesPerInstanceBinding));
    id.word(uint32_t(m.indexBufferBinding)); id.word(uint32_t(m.indexTypeBinding));
    const auto& u=shader.uniforms;
    id.word(uint32_t(u.offset_remapped)); id.word(uint32_t(u.offset_uniformRegister));
    id.word(uint32_t(u.count_uniformRegister)); id.word(uint32_t(u.offset_alphaTestRef));
    id.word(uint32_t(u.offset_pointSize)); id.word(uint32_t(u.offset_fragCoordScale));
    id.words(u.offset_framebufferFetchSize); id.word(uint32_t(u.offset_windowSpaceToClipSpaceTransform));
    id.words(u.offset_texScale); id.words(u.offset_texLodBias); id.words(u.offset_texSharp); id.word(uint32_t(u.offset_verticesPerInstance));
    id.words(u.offset_streamoutBufferBase); id.word(uint32_t(u.offset_endOfBlock));
    const auto& r=shader.descriptorRanks;
    id.words(r.blocks); id.words(r.textures); id.word(r.support); id.word(r.count); id.word(r.valid ? 1 : 0);
    return id.value();
}
bool same_output(const Shader& a, const Shader& b) {
    if (a.vertex != b.vertex || !(a.sourceId == b.sourceId) ||
        std::memcmp(&a.mapping, &b.mapping, sizeof a.mapping) ||
        std::memcmp(&a.uniforms, &b.uniforms, sizeof a.uniforms) ||
        std::memcmp(&a.descriptorRanks, &b.descriptorRanks, sizeof a.descriptorRanks)) return false;
    // Verification modes still have both texts: confirm the identity byte for byte.
    if (retain_shader_source() && a.source_text() != b.source_text()) {
        fprintf(stderr, "[vulkan] shader source hash collision (%u bytes); not shared\n",
                unsigned(a.sourceId.length));
        return false;
    }
    return true;
}
// A translation job owns every byte read by the legacy decompiler. Fetch
// groups contain interior pointers, so a shallow fetch copy is insufficient.
struct TranslationInput {
    std::array<uint32_t, gx2::kNumRegs> regs;
    std::vector<uint8_t> program;
    LatteFetchShader fetch;
    std::vector<std::vector<LatteParsedFetchShaderAttribute>> attributes;
    bool hasFetch = false;
    TranslationInput(const uint32_t* sourceRegs, uint32_t address, uint32_t size,
                     const LatteFetchShader* sourceFetch) {
        std::copy_n(sourceRegs, regs.size(), regs.begin());
        const auto* bytes = static_cast<const uint8_t*>(ppc_ptr(address));
        program.assign(bytes, bytes + size);
        if (!sourceFetch) return;
        hasFetch = true;
        fetch.key = sourceFetch->key;
        fetch.attributeBufferMask = sourceFetch->attributeBufferMask;
        fetch.vkPipelineHashFragment = sourceFetch->vkPipelineHashFragment;
        fetch.mtlFetchVertexManually = sourceFetch->mtlFetchVertexManually;
        fetch.m_cacheHash = sourceFetch->m_cacheHash;
        fetch.m_isRegistered = false;
        attributes.reserve(sourceFetch->bufferGroups.size() + sourceFetch->bufferGroupsInvalid.size());
        auto copyGroups = [&](const auto& source, auto& destination) {
            destination.reserve(source.size());
            for (const auto& group : source) {
                if (group.attribCount < 0 || (group.attribCount && !group.attrib))
                    throw std::runtime_error("invalid fetch translation snapshot");
                attributes.emplace_back();
                auto& owned = attributes.back();
                if (group.attribCount) owned.assign(group.attrib, group.attrib + group.attribCount);
                destination.push_back(group);
                destination.back().attrib = owned.data();
            }
        };
        copyGroups(sourceFetch->bufferGroups, fetch.bufferGroups);
        copyGroups(sourceFetch->bufferGroupsInvalid, fetch.bufferGroupsInvalid);
    }
};
std::mutex decompilerMutex;
UniformPackPlan make_uniform_pack_plan(const LatteDecompilerShaderResourceMapping& mapping,
                                       const LatteDecompilerOutputUniformOffsets& offsets,
                                       const LatteDecompilerShader& dec) {
    UniformPackPlan plan;
    plan.built = true;
    plan.bufferSize = uint32_t((std::max(offsets.offset_endOfBlock, 16) + 15) & ~15);
    for (int i = 0; i < 16; ++i)
        if (mapping.uniformBuffersBindingPoint[i] >= 0) plan.activeUniformBlockMask |= uint16_t(1u << i);
    for (int unit = 0; unit < LATTE_NUM_MAX_TEX_UNITS; ++unit) {
        if (offsets.offset_texScale[unit] >= 0) plan.texScaleMask |= 1u << unit;
        if (offsets.offset_texLodBias[unit] >= 0) plan.texLodBiasMask |= 1u << unit;
        if (offsets.offset_texSharp[unit] >= 0) plan.texSharpMask |= 1u << unit;
    }
    if (offsets.offset_remapped >= 0) {
        for (const auto& entry : dec.list_remappedUniformEntries_register) {
            const int dstOff = offsets.offset_remapped + entry.mappedIndexOffset;
            if (dstOff < 0 || uint32_t(dstOff) + 16 > plan.bufferSize) continue;
            const uint32_t srcWord = uint32_t(entry.indexOffset / 4);
            const uint32_t dstByte = uint32_t(dstOff);
            if (!plan.regSpans.empty()) {
                auto& prev = plan.regSpans.back();
                if (prev.srcOffset + prev.bytes / 4 == srcWord && prev.dstOffset + prev.bytes == dstByte) {
                    prev.bytes += 16;
                    continue;
                }
            }
            plan.regSpans.push_back({srcWord, dstByte, 16});
        }
        for (const auto& group : dec.list_remappedUniformEntries_bufferGroups) {
            const uint32_t spanStart = uint32_t(plan.bufSpans.size());
            uint32_t maxEnd = 0;
            for (const auto& entry : group.entries) {
                const int dstOff = offsets.offset_remapped + entry.mappedIndexOffset;
                if (dstOff < 0 || uint32_t(dstOff) + 16 > plan.bufferSize) continue;
                const uint32_t srcByte = uint32_t(entry.indexOffset);
                const uint32_t dstByte = uint32_t(dstOff);
                maxEnd = std::max(maxEnd, srcByte + 16);
                if (plan.bufSpans.size() > spanStart) {
                    auto& prev = plan.bufSpans.back();
                    if (prev.srcOffset + prev.bytes == srcByte && prev.dstOffset + prev.bytes == dstByte) {
                        prev.bytes += 16;
                        continue;
                    }
                }
                plan.bufSpans.push_back({srcByte, dstByte, 16});
            }
            const uint32_t spanCount = uint32_t(plan.bufSpans.size()) - spanStart;
            if (spanCount > 0)
                plan.bufGroups.push_back({uint32_t(group.kcacheBankIdOffset / 4), maxEnd, spanStart, spanCount});
        }
    }
    return plan;
}
// Latte program -> GLSL and its binding metadata (no SPIR-V). Also used by the verify mode, which
// translates again under the current registers and compares.
bool decompile(Shader& shader, const uint32_t* regs, bool vertex, LatteFetchShader* fetch,
               uint32_t address, uint32_t size, uint64_t base, bool packReplacement, const PsLink& link,
               uint8_t* program, bool clip) {
    std::lock_guard translationLock(decompilerMutex);
    if (!g_renderer || g_renderer->GetType() != RendererAPI::Vulkan) {
        shader.error = "Vulkan renderer was not selected before shader translation"; return false;
    }
    if ((regs[Latte::REGADDR::VGT_GS_MODE] & 3) != 0) {
        shader.error = "geometry shaders are not implemented by this Vulkan backend"; return false;
    }
    if (vertex && !fetch) { shader.error = "vertex shader has no fetch program"; return false; }
    LatteShader_UpdatePSInputs(const_cast<uint32_t*>(regs));
    LatteDecompilerOptions options;
    if (!vertex && link.linked) {
        options.linkPSInputsToVS = true;
        options.vsOutputSemantics = link.exports;
    }
    // the GPU's MUL/MULADD give 0*anything=0 (rsqrt(0)*0 is NaN otherwise: black letter in the Rito
    // mail sorting game); Cemu's default too. WWHD_STRICT_MUL=0 turns it off for comparisons
    static const bool strictMul = !getenv("WWHD_STRICT_MUL") || strcmp(getenv("WWHD_STRICT_MUL"), "0");
    options.strictMul = strictMul;
    // pixel colours without NaN / infinity (LatteDecompiler.h): the thunderstorm's flash at sea blacked out
    // the 3D picture for a few frames. WWHD_NAN_GUARD=0: as the shader computes them
    static const bool nanGuard = !getenv("WWHD_NAN_GUARD") || strcmp(getenv("WWHD_NAN_GUARD"), "0");
    options.finiteColorOutputs = nanGuard;
    uint64_t packBase=0;
    if(mods::cemu::has_shaders()) {
        packBase=cemu_pack_hash::base(program,size,regs,vertex,fetch);
        options.legacyGraphicPackUniforms=!vertex&&mods::cemu::legacy_pixel_uniforms(packBase);
    }
    const uint64_t decompilerBase=mods::cemu::has_shaders()?packBase:base;
    const auto fixes = vertex ? ::gfx::area_sample::Program{} : ::gfx::area_sample::pixel_program(program, size);
    options.areaSampledTextures = fixes.units;
    // MoltenVK can't apply the sampler's mipLodBias: the shader adds it (gfx/sampler_lod_bias.h)
    options.emulateSamplerLodBias = !R.samplerMipLodBias;
    // the glyph samples of the text shaders (gfx/sharp_text.h)
    options.sharpTextTextures = vertex ? 0 : ::gfx::sharp_text::pixel_units(program, size);
    LatteDecompilerOutput_t output{};
    auto translate = [&] {
        if (vertex) LatteDecompiler_DecompileVertexShader(decompilerBase, const_cast<uint32_t*>(regs),
            program, size, fetch, options, &output);
        else LatteDecompiler_DecompilePixelShader(decompilerBase, const_cast<uint32_t*>(regs),
            program, size, options, &output);
        return output.shader && !output.shader->hasError && output.shader->strBuf_shaderSource;
    };
    if (!translate()) {
        free_decompiler(output.shader); shader.error = "Latte GLSL translation failed"; return false;
    }
    if ((options.areaSampledTextures || options.emulateSamplerLodBias || options.sharpTextTextures) && packReplacement && mods::cemu::has_shaders() &&
        !mods::cemu::shader_source(packBase, cemu_pack_hash::auxiliary(*output.shader, regs, vertex), vertex).empty()) {
        // a graphics pack replaces this shader: translate it as Cemu does, so its interface matches
        free_decompiler(output.shader);
        options.areaSampledTextures = 0;
        options.emulateSamplerLodBias = false;
        options.sharpTextTextures = 0;
        output = LatteDecompilerOutput_t{};
        if (!translate()) {
            free_decompiler(output.shader); shader.error = "Latte GLSL translation failed"; return false;
        }
    }
    shader.dec = FinishDecompiledShader(output);
    shader.mapping = output.resourceMappingVK;
    shader.descriptorRanks = make_descriptor_rank_plan(shader.mapping, *shader.dec);
    shader.uniforms = output.uniformOffsetsVK;
    shader.uniformPlan = make_uniform_pack_plan(shader.mapping, shader.uniforms, *shader.dec);

    shader.glsl = shader.dec->strBuf_shaderSource->c_str();
    if (options.areaSampledTextures && ::gfx::area_sample::rewrite(shader.glsl, fixes, false, shader.shadowTwin, shader.fracGrid) <= 0)
        fprintf(stderr, "[vulkan] pixel shader %08X: upscaling fix not applied\n", address);
    if (options.sharpTextTextures && ::gfx::sharp_text::rewrite(shader.glsl, options.sharpTextTextures, false) <= 0)
        fprintf(stderr, "[vulkan] pixel shader %08X: sharper text not applied\n", address);
    // Depth-aware and Hybrid: the unit reads the double-wide stand-in of the light buffer (draw.cpp
    // full_shadow_image): every read takes the game's levels from its left half and the shadow's components from
    // level 0 of its right half, the full-resolution shadow (a read at a LOD above 0 the soft one, at 0 the sharp)
    if (!vertex && shader.fullShadow) {
        const uint32_t unit = (shader.fullShadow & 0xFF) - 1, mask = shader.fullShadow >> 8 & 0xF;
        // 1 + the components of G and of R: the level-0 read's G from the right half's R (smaller twins), or 0
        const uint32_t green = shader.fullShadow >> 16 & 7, red = shader.fullShadow >> 20 & 7;
        const std::string name = "textureUnitPS" + std::to_string(unit);
        const std::string from = "textureLod(" + name + ", ";
        const std::string to = "wwhdFullShadow(" + name + ", ";
        // only when every use of the unit besides its declaration is such a read (any other would take the
        // stand-in as it is)
        int uses = 0, reads = 0;
        for (size_t at = shader.glsl.find(name); at != std::string::npos; at = shader.glsl.find(name, at + 1)) {
            const char next = at + name.size() < shader.glsl.size() ? shader.glsl[at + name.size()] : ';';
            if (next != ';' && (next < '0' || next > '9')) uses++;  // not the declaration, nor unit 10+
        }
        for (size_t at = shader.glsl.find(from); at != std::string::npos; at = shader.glsl.find(from, at + 1)) reads++;
        int count = 0;
        if (reads == uses)
            for (size_t at = shader.glsl.find(from); at != std::string::npos;
                 at = shader.glsl.find(from, at + to.size())) {
                shader.glsl.replace(at, from.size(), to);
                count++;
            }
        const size_t entry = shader.glsl.find("void main(");
        if (count && entry != std::string::npos) {
            char sharp[128] = "    if (lod <= 0.0) return v;\n";
            if (green && red)  // the sharp shadow at the pixel, on its own surface (draw_shadow_upsample with depth)
                std::snprintf(sharp, sizeof sharp, "    if (lod <= 0.0) { v[%u] = f[%u]; return v; }\n", green - 1, red - 1);
            char helper[1280];
            std::snprintf(helper, sizeof helper,
                "vec4 wwhdFullShadow(sampler2D t, vec2 uv, float lod) {\n"
                "    float edge = 0.5 / float(textureSize(t, 1).x);  // a level-1 texel: no bilinear read crosses the halves\n"
                "    vec2 a = vec2(clamp(uv.x * 0.5, edge, 0.5 - edge), uv.y);\n"
                "    vec4 v = textureLod(t, a, lod);\n"
                "%s"
                "    ivec2 s = ivec2(textureSize(t, 0).x / 2, textureSize(t, 0).y);  // the shadow's own pixel, no neighbour\n"
                "    ivec2 q = clamp(ivec2(uv * vec2(s)), ivec2(0), s - 1);\n"
                "    vec4 f = texelFetch(t, q + ivec2(s.x, 0), 0);\n"
                "%s"
                "    return mix(v, f, bvec4(%s, %s, %s, %s));\n}\n",
                green && red ? "" : sharp, green && red ? sharp : "",
                mask & 1 ? "true" : "false",
                mask & 2 ? "true" : "false", mask & 4 ? "true" : "false", mask & 8 ? "true" : "false");
            shader.glsl.insert(entry, helper);
        } else {
            shader.fullShadow = 0;  // nothing to rewrite: the draw keeps the game's light buffer
        }
    }
    shader.gatherUnits = vertex ? 0 : ::gfx::area_sample::gathered_units(shader.glsl, false);
    // depth-aware shadow softening (gfx/area_sample.h): the twin translation of the chain's blur, which reads
    // a negative tex0 scale, or the mask, whose twin translation writes the depth key (the game's own
    // translations of both are as before the option)
    shader.edgeBlur = !vertex && options.areaSampledTextures &&
        (shader.glsl.find("uf_tex0Scale.x < 0.0") != std::string::npos ||
         (fixes.fix == ::gfx::area_sample::Fix::GatherRays &&
          (shader.shadowTwin ? shader.glsl.find("wwhdShadowKey(") != std::string::npos
                             : ::gfx::area_sample::shadow_keyable(shader.glsl))));
    if (options.areaSampledTextures && !shader.edgeBlur &&
        (fixes.fix == ::gfx::area_sample::Fix::GatherRays ||
         (fixes.fix == ::gfx::area_sample::Fix::GuestTapsLevel0 && shader.shadowTwin)))
        fprintf(stderr, "[vulkan] pixel shader %08X: depth-aware shadow softening not applied\n", address);
    if (vertex) {
        // Depth-only and shaded variants must rasterize identical positions.
        // Match Metal's [[invariant]] position output for multipass depth tests.
        auto main = shader.glsl.find("void main(");
        if (main != std::string::npos)
            shader.glsl.insert(main, "invariant gl_Position;\n");
    }
    if(packReplacement && mods::cemu::has_shaders()) {
        auto packAux=cemu_pack_hash::auxiliary(*shader.dec,regs,vertex);
        auto custom=mods::cemu::shader_source(packBase,packAux,vertex);
        // graphics-pack vertex shaders decode raw guest attributes themselves: not with CPU-converted ones
        bool convertedInputs = false;
        if (vertex) for (const auto& group : fetch->bufferGroups)
            convertedInputs |= cpu_vertex_count(group, R.vertexDiagnostics.cpuClasses) != 0;
        if(vertex&&!custom.empty()&&convertedInputs) {
            fprintf(stderr,"[cemu-pack] %016llx_%016llx_vs skipped: Convert vertices on the CPU is on\n",
                (unsigned long long)packBase,(unsigned long long)packAux);
            custom.clear();
        }
        if(!custom.empty()) {
            if(!vertex&&link.unfed) {
                // the inputs the translation made constants (ps_link), with the same values
                const char* values[32]={};
                for(uint32_t f=0;f<GPU7_PS_MAX_INPUTS&&f<32;f++)
                    if(link.unfed&(1u<<f))values[f]=LattePSInputDefaultGLSL(regs[mmSPI_PS_INPUT_CNTL_0+f]);
                custom=mods::cemu::const_pixel_inputs(std::move(custom),values);
            }
            std::string error;
            auto replacement=compile_glsl(custom,vertex,&error);
            std::string originalError;
            auto original=compile_glsl(shader.glsl,vertex,&originalError);
            bool accepted=!replacement.empty()&&!original.empty()&&
                mods::cemu::compatible_shader_interface(original,replacement,error);
            if(accepted && key_verify_rate()) shader.translatedGlsl=shader.glsl;
            if(accepted) { shader.glsl=std::move(custom); shader.gatherUnits=0; shader.edgeBlur=false; shader.fullShadow=0; }  // its own uniforms
            if(error.empty()&&!accepted)error=originalError.empty()?"Shader compilation failed":originalError;
            mods::cemu::report_shader(packBase,packAux,vertex,accepted,error);
            fprintf(stderr,"[cemu-pack] %016llx_%016llx_%s %s%s\n",
                (unsigned long long)packBase,(unsigned long long)packAux,vertex?"vs":"ps",
                accepted?"applied":"rejected: ",accepted?"":error.c_str());
        }
    }
    if (vertex && depth_clamp_variant_wanted(regs)) {
        static int applied = 0, missed = 0;
        if (clamp_position_depth(shader.glsl)) {
            if (++applied <= 5 || (applied & (applied - 1)) == 0)
                fprintf(stderr, "[vulkan] vertex shader %08X: near-plane depth clamp variant (%d so far)\n", address, applied);
        } else if (missed++ < 10)  // a graphics-pack vertex shader without the decompiler's SET_POSITION: drawn unclamped
            fprintf(stderr, "[vulkan] vertex shader %08X: depth clamp emulation not applied (no SET_POSITION)\n", address);
    }
    // A stage the rewrite can't change (a graphics-pack shader without the decompiler's SET_POSITION
    // or main) keeps its normal text; translate_stages then takes both stages of its draws without
    // the rewrite, and their pipeline without the clamp (pair_clips): the normal path, not a failure.
    if (clip) {
        static int missed = 0;  // decompilerMutex
        if (clip_emulation::rewrite(shader.glsl, vertex)) shader.clipVarying = true;
        else if (missed++ < 10)
            fprintf(stderr, "[vulkan] %s shader %08X: depth clipping in shaders not applied (%s); its draws use "
                    "the normal path\n", vertex ? "vertex" : "pixel", address, vertex ? "no SET_POSITION" : "no main");
    }
    if (vertex && R.vertexFormats.fallbackMask) {
        uint32_t tailLocation = vertex_tail_location(shader.mapping.attributeMapping);
        // Rewrite the input declaration, leaving every existing endian/sign/
        // normalization decoder intact. Vulkan supplies w=1 for native RGB.
        // Apply after pack replacement too: packs use the same raw interface.
        for (const auto& group : fetch->bufferGroups) {
            for (int i = 0; i < group.attribCount; ++i) {
                const auto& attribute = group.attrib[i];
                if (cpu_vertex_selected(attribute, R.vertexDiagnostics.cpuClasses) || !R.vertexFormats.fallback(vertex_format(attribute.format))) continue;
                const auto location = shader.mapping.attributeMapping[attribute.semanticId];
                if (location < 0) continue;
                const auto name = "attrDataSem" + std::to_string(attribute.semanticId);
                if (!rewrite_vertex_fallback_input(shader.glsl, name, location, tailLocation) ||
                    (!shader.translatedGlsl.empty() &&
                     !rewrite_vertex_fallback_input(shader.translatedGlsl, name, location, tailLocation))) {
                    shader.error = "cannot adapt graphics-pack vertex input for RGB fallback";
                    return false;
                }
                ++tailLocation;
            }
        }
    }
    // Rewrites and graphics-pack validation above have consumed the original
    // decompiler text. Keep its metadata, but release this independent copy;
    // exact aliases, verification and debug export use glsl/translatedGlsl.
    delete shader.dec->strBuf_shaderSource;
    shader.dec->strBuf_shaderSource = nullptr;
    return true;
}
bool translate_owned(Shader& shader, const uint32_t* regs, bool vertex,
                     LatteFetchShader* fetch, uint32_t address, uint32_t size,
                     uint64_t base, bool packReplacement, const PsLink& link,
                     uint64_t frame, uint64_t key, bool clip) {
    auto input = std::make_shared<TranslationInput>(regs, address, size, fetch);
    auto work = [&, input, vertex, address, size, base, packReplacement, link, frame, key, clip] {
        const auto cpu = stutter::trace().enabled() ? stutter::thread_cpu_now() : 0;
        const auto start = stutter::now();
        // Never let a borrowed fetch pointer escape the owned job, including
        // a translation or diagnostic allocation exception.
        struct FetchLease {
            Shader& shader;
            ~FetchLease() { if (shader.dec) shader.dec->compatibleFetchShader = nullptr; }
        } lease{shader};
        try {
            const bool ok = decompile(shader, input->regs.data(), vertex,
                input->hasFetch ? &input->fetch : nullptr, address, size, base,
                packReplacement, link, input->program.data(), clip);
            stutter::trace().add("shader_translation", frame, key, start, stutter::now(),
                ok ? 0 : -1, stutter::cpu_elapsed(cpu));
        } catch (...) {
            free_decompiler(shader.dec);
            shader.dec = nullptr;
            throw;
        }
    };
    const char* option = std::getenv("WWHD_VK_ASYNC_TRANSLATION");
    if (option && !std::strcmp(option, "0")) work();
    else {
        auto done = submit_shader_translation(work);
        std::exception_ptr presentationError;
        const auto requested = stutter::now();
        while (done.wait_for(std::chrono::milliseconds(1)) != std::future_status::ready) {
            if (frame != ~uint64_t{0} && !presentationError) try {
                begin_pipeline_pending_frame();
                present_completed_frame_while_pipeline_pending();
            } catch (...) { presentationError = std::current_exception(); }
        }
        done.get();
        stutter::trace().add("translation_wait", frame, key, requested, stutter::now(),
            shader.dec ? 0 : -1);
        if (presentationError) std::rethrow_exception(presentationError);
    }
    if (shader.dec) shader.dec->compatibleFetchShader = fetch;
    return shader.dec && shader.error.empty();
}
std::unordered_map<uint64_t, uint64_t> verifiedKeys;  // legacy key -> full narrow key
void first_difference(const std::string& a, const std::string& b, std::string& left, std::string& right) {
    size_t at = 0;
    while (at < a.size() && at < b.size() && a[at] == b[at]) ++at;
    auto line = [&](const std::string& s) {
        size_t begin = s.rfind('\n', at ? at - 1 : 0);
        begin = begin == std::string::npos || at == 0 ? 0 : begin + 1;
        size_t end = s.find('\n', at);
        return s.substr(begin, std::min<size_t>((end == std::string::npos ? s.size() : end) - begin, 160));
    };
    left = line(a); right = line(b);
}
void verify_key(const uint32_t* regs, bool vertex, LatteFetchShader* fetch, uint64_t fsKey,
                uint32_t address, uint32_t size, uint64_t base, uint64_t key, const Shader& shader,
                const PsLink& link, bool clip, bool fracGrid) {
    const uint32_t rate = key_verify_rate();
    if (!rate || !shader.dec) return;
    uint64_t legacy = legacy_state_hash(regs, base, vertex, clip) ^ (vertex ? fsKey * 31 : 0) ^
                      (fracGrid ? 0xF4AC61D000000000ull : 0);
    if (vertex && mods::cemu::has_shaders())
        legacy ^= uint64_t(regs[REGADDR::PA_CL_VTE_CNTL]) * 0x9E3779B97F4A7C15ull;
    auto [it, inserted] = verifiedKeys.emplace(legacy, key);
    if (!inserted) {
        if (it->second != key) ++stats.verifySplitKeys;  // narrower is allowed to be finer, never coarser
        return;
    }
    if (rate > 1 && ((legacy * 0x9E3779B97F4A7C15ull) >> 40) % rate) return;
    auto started = std::chrono::steady_clock::now();
    Shader reference;
    reference.vertex = vertex;
    reference.shadowTwin = shader.shadowTwin;
    reference.fracGrid = fracGrid;
    reference.fullShadow = shader.fullShadow;
    bool built = translate_owned(reference, regs, vertex, fetch, address, size, base, false, link, ~uint64_t{0}, key, clip);
    ++stats.verifyChecks;
    const std::string& translated = shader.translatedGlsl.empty() ? shader.source_text() : shader.translatedGlsl;
    if (!built || reference.source_text() != translated ||
        std::memcmp(&reference.mapping, &shader.mapping, sizeof shader.mapping) ||
        std::memcmp(&reference.uniforms, &shader.uniforms, sizeof shader.uniforms) ||
        std::memcmp(&reference.descriptorRanks, &shader.descriptorRanks, sizeof shader.descriptorRanks)) {
        ++stats.verifyViolations;
        std::string left, right;
        first_difference(translated, reference.source_text(), left, right);
        fprintf(stderr, "[vulkan shader key] VIOLATION %s %08X key %016llx legacy %016llx: %s; cached \"%s\" vs now \"%s\"\n",
                vertex ? "vs" : "ps", address, (unsigned long long)key, (unsigned long long)legacy,
                !built ? reference.error.c_str() : reference.source_text() != translated ? "GLSL differs" : "binding metadata differs",
                left.c_str(), right.c_str());
    }
    free_decompiler(reference.dec);
    stats.verifyNs += std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now() - started).count();
}
}

void select_renderer() {
    finish_shader_translation_worker();
    std::lock_guard lock(decompilerMutex);
    g_renderer = std::make_unique<VulkanRenderer>();
}

std::vector<uint32_t> compile_glsl(const std::string& source, bool vertex, std::string* error) {
    auto result = compile_shader(source, vertex ? ShaderStage::Vertex : ShaderStage::Fragment,
                                 ~uint64_t{0}, 0, {}, async_shaders_enabled());
    if (error) *error = std::move(result.error);
    return std::move(result.words);
}
std::vector<uint32_t> compile_compute(const std::string& source, std::string* error) {
    auto result = compile_shader(source, ShaderStage::Compute, ~uint64_t{0}, 0, {}, async_shaders_enabled());
    if (error) *error = std::move(result.error);
    return std::move(result.words);
}

DescriptorRankPlan make_descriptor_rank_plan(const LatteDecompilerShaderResourceMapping& mapping,
                                             const LatteDecompilerShader& shader) {
    DescriptorRankPlan plan;
    static_assert(17 + LATTE_NUM_MAX_TEX_UNITS < DescriptorRankPlan::unused);
    struct Binding { int value; uint8_t kind, slot; };
    std::array<Binding, 17 + LATTE_NUM_MAX_TEX_UNITS> bindings{};
    size_t count = 0;
    auto add = [&](int value, uint8_t kind, uint8_t slot) {
        if (value >= 0) bindings[count++] = {value, kind, slot};
    };
    for (uint8_t i = 0; i < 16; ++i) add(mapping.uniformBuffersBindingPoint[i], 0, i);
    add(mapping.uniformVarsBufferBindingPoint, 1, 0);
    for (uint8_t i = 0; i < LATTE_NUM_MAX_TEX_UNITS; ++i)
        add(mapping.textureUnitToBindingPoint[i], 2, i);
    // Unexpected duplicate texture writes retain the original preparation/sort.
    std::array<bool, LATTE_NUM_MAX_TEX_UNITS> seen{};
    if (shader.textureUnitListCount < 0 || shader.textureUnitListCount > LATTE_NUM_MAX_TEX_UNITS)
        return plan;
    for (int i = 0; i < shader.textureUnitListCount; ++i) {
        const auto unit = shader.textureUnitList[i];
        if (unit >= LATTE_NUM_MAX_TEX_UNITS) return plan;
        if (mapping.textureUnitToBindingPoint[unit] >= 0) {
            if (seen[unit]) return plan;
            seen[unit] = true;
        }
    }
    std::sort(bindings.begin(), bindings.begin() + count,
              [](const auto& a, const auto& b) { return a.value < b.value; });
    for (size_t rank = 0; rank < count; ++rank) {
        if (rank && bindings[rank-1].value == bindings[rank].value) return DescriptorRankPlan{};
        const auto& binding = bindings[rank];
        if (binding.kind == 0) plan.blocks[binding.slot] = uint8_t(rank);
        else if (binding.kind == 1) plan.support = uint8_t(rank);
        else plan.textures[binding.slot] = uint8_t(rank);
    }
    plan.count = uint8_t(count);
    plan.valid = true;
    return plan;
}

LatteFetchShader* get_fetch_shader(const uint32_t* regs, uint64_t* keyOut, uint64_t frame) {
  gfxvk::draw_locks::Guard locked(gfxvk::draw_locks::kShaders);  // (draw threads: a shared cache)
    ++stats.fetchLookups;
    if (keyOut) *keyOut = 0;
    static const bool memo = [] {
        const char* e = std::getenv("WWHD_VK_FETCH_MEMO");
        return e && !std::strcmp(e, "1");
    }();
    const bool cacheLast = memo && frame != ~uint64_t{0};
    if (!cacheLast && fetchFrontDirty) { fetchFront = {}; fetchFrontDirty = false; }
    uint32_t address = regs[mmSQ_PGM_START_FS] << 8;
    if (!address) return nullptr;
    const uint32_t firstWord = ld32(address);
    if (firstWord == 0x57574641u && uint64_t(address) + 32 <= 0x100000000ull &&
        !std::memcmp(ppc_ptr(address), "WWFA0001", 8)) {
        const auto* p = reinterpret_cast<const uint8_t*>(ppc_ptr(address));
        auto word = [](const uint8_t* q) { return uint32_t(q[0]) | uint32_t(q[1]) << 8 |
            uint32_t(q[2]) << 16 | uint32_t(q[3]) << 24; };
        const uint32_t count = word(p + 16);
        if (count > 64) return nullptr;
        const uint64_t key = uint64_t(word(p + 8)) | uint64_t(word(p + 12)) << 32;
        if (keyOut) *keyOut = key;
        if (auto it = fetchShaders.find(key); it != fetchShaders.end()) return it->second;
        auto* fetch = gx2::decode_fetch_attributes(address, 32 + count * 52, nullptr);
        if (fetch) fetchShaders.emplace(key, fetch);
        return fetch;
    }
    bool compact = firstWord == 0x57574653u;
    uint32_t count = compact ? ld32(address + 4) : 0;
    if (compact && count > 64) return nullptr;
    uint32_t size = compact ? 16 + count * 16 : regs[mmSQ_PGM_START_FS + 1] << 3;
    if (!size || size > 0x1000 || uint64_t(address) + size > 0x100000000ull) return nullptr;
    // Header reads and all range validation above remain fresh on every draw.
    // The body follows the existing once-per-frame program_hash contract.
    auto& fslot = fetchFront[((address >> 4) ^ (size >> 2)) & (fetchFront.size() - 1)];
    if (cacheLast && fslot.fetch && fslot.frame == frame &&
        fslot.address == address && fslot.size == size &&
        fslot.compact == compact && fslot.count == count) {
        ++stats.fetchLastHits;
        if (keyOut) *keyOut = fslot.key;
        return fslot.fetch;
    }
    uint64_t key = program_hash(address, size, frame);
    if (keyOut) *keyOut = key;
    auto remember = [&](LatteFetchShader* fetch) {
        if (cacheLast && fetch) {
            fslot = {frame, key, address, size, count, compact, fetch};
            fetchFrontDirty = true;
        }
        return fetch;
    };
    if (auto it = fetchShaders.find(key); it != fetchShaders.end()) return remember(it->second);
    auto* fetch = compact ? gx2::build_fetch_shader(address)
        : LatteShaderRecompiler_createFetchShader(key, const_cast<uint32_t*>(regs),
                                                  reinterpret_cast<uint32_t*>(ppc_ptr(address)), size);
    if (!compact) gx2::normalize_fetch_shader(fetch);
    fetchShaders.emplace(key, fetch);
    return remember(fetch);
}

namespace {
std::vector<Shader*> pendingShaderRecords;
// Pending compilations by source key: identical final GLSL (same identity)
// shares one compile. Only the identity is kept; the compiler job owns its copy.
std::unordered_map<uint64_t, std::pair<ShaderSourceId, std::weak_ptr<ShaderBinary>>> pendingBinarySources;
SpirvWords cache_shader_words(uint64_t key, ShaderSourceId source, bool vertex,
                              std::vector<uint32_t> words, uint64_t frame) {
    if (words.empty()) return {};
    auto cached = diskShaders.find(key);
    if (cached != diskShaders.end() && cached->second.vertex == vertex &&
        cached->second.source == source && *cached->second.words == words)
        return cached->second.words;

    auto shared = std::make_shared<const std::vector<uint32_t>>(std::move(words));
    if (source.length > maxSourceBytes || !diskcache::spirv_valid(*shared) || diskShaders.size() >= maxCacheEntries)
        return shared;
    // Variants with the same final words share one copy (and one module in the file).
    bool fresh;
    shared = diskWords.intern(shared, fresh);
    const size_t oldBytes = cached == diskShaders.end() ? 0 : diskcache::record_bytes(0, false);
    const size_t newBytes = diskcache::record_bytes(shared->size(), fresh);
    if (newBytes <= maxCacheBytes - (diskBytes - oldBytes)) {
        DiskShader entry;
        entry.source = source; entry.words = shared; entry.vertex = vertex;
        diskShaders.insert_or_assign(key, std::move(entry));
        diskBytes = diskBytes - oldBytes + newBytes;
        ++diskRevision; diskDirty = !diskPath.empty(); diskChangedFrame = frame;
    }
    return shared;
}
void publish_shader_binary(Shader& shader, uint64_t frame) {
    if (!shader.binary) return;
    auto binary = shader.binary;
    auto result = binary->get();
    shader.error = std::move(result.error);
    if (!binary->accounted) {
        binary->accounted = true;
        ++stats.spirvCompiles;
        stats.spirvCompileNs += result.compileNs;
    }
    const auto key = shader.spirvKey;
    shader.spirvWords = cache_shader_words(key, shader.sourceId, shader.vertex, std::move(result.words), frame);
    // Only this compilation's source lease has ended. A hash collision or a
    // newer submission may have replaced the map entry while it was pending.
    release_pending_shader_source(pendingBinarySources, key, binary);
    shader.binary.reset();
}
void poll_shader_binaries(uint64_t frame, bool drain = false) {
    size_t retained = 0;
    for (auto* shader : pendingShaderRecords) {
        if (drain || shader_binary_ready(shader->binary)) publish_shader_binary(*shader, frame);
        else pendingShaderRecords[retained++] = shader;
    }
    pendingShaderRecords.resize(retained);
}
}
std::vector<uint32_t> compile_cached_glsl(const std::string& source, bool vertex, uint64_t frame, std::string* error) {
    gfxvk::draw_locks::Guard locked(gfxvk::draw_locks::kShaders);
    initialize_disk_cache();
    // Keep diagnostic precision changes out of the ordinary cache.
    if (diskPath.empty() || full_precision_enabled() || source.size() > maxSourceBytes)
        return compile_glsl(source, vertex, error);
    const uint64_t key = source_cache_key(source, vertex);
    const auto id = shader_source_id(source);
    auto cached = diskShaders.find(key);
    if (cached != diskShaders.end() && cached->second.vertex == vertex && cached->second.source == id) {
        if (error) error->clear();
        return *cached->second.words;
    }
    auto words = cache_shader_words(key, id, vertex, compile_glsl(source, vertex, error), frame);
    return words ? *words : std::vector<uint32_t>{};
}
namespace { thread_local uint64_t lastVariantKey = 0; }
uint64_t last_translated_variant_key() { return lastVariantKey; }
uint32_t g_fullShadowVariant = 0;
Shader* translate(const uint32_t* regs, bool vertex, LatteFetchShader* fetch, uint64_t fsKey,
                  uint64_t frame, uint64_t stateGeneration, const Shader* linkedVs, bool clipAllowed,
                  bool shadowTwin, bool fracGridReq) {
  gfxvk::draw_locks::Guard locked(gfxvk::draw_locks::kShaders);  // (draw threads: a shared cache)
    lastVariantKey = 0;
    const bool clip = clipAllowed && clip_emulation_wanted_regs(regs);
    if (!pendingShaderRecords.empty()) [[unlikely]] poll_shader_binaries(frame);
    ++stats.lookups;
    shadowTwin &= !vertex;
    const bool wantFrac = !vertex && !shadowTwin && fracGridReq;
    const uint32_t fullShadow = vertex || shadowTwin ? 0 : g_fullShadowVariant;
    const uint32_t start = vertex ? mmSQ_PGM_START_VS : mmSQ_PGM_START_PS;
    const uint32_t address = regs[start] << 8, size = regs[start + 1] << 3;
    const bool cacheLast = frame != ~uint64_t{0} && stateGeneration != ~uint64_t{0};
    auto& last = lastShaders[vertex ? 0 : 1];
    const uint32_t primitive = regs[REGADDR::VGT_PRIMITIVE_TYPE] & 0x3F;
    const bool psLinked = !vertex && linkedVs && linkedVs->dec;
    const uint32_t psVsMask = psLinked ? linkedVs->dec->outputParameterMask : 0xFFFFFFFFu;
    const uint32_t psAlpha = !vertex ? ((regs[REGADDR::SX_ALPHA_TEST_CONTROL] & 8) ? (regs[REGADDR::SX_ALPHA_TEST_CONTROL] & 0xF) : 0u) : 0u;
    const uint64_t salt = (vertex ? R.vertexFormats.shader_salt() : 0) ^ R.vertexDiagnostics.shader_salt();
    const bool useStageFront = cacheLast && regs == gx2::regs() && !key_verify_rate();
    StageCacheEntry* stageSlot = nullptr;
    uint64_t stageGen = 0;
    if (useStageFront) {
        stageGen = vertex ? g_vk_vs_shader_gen : g_vk_ps_shader_gen;
        const size_t idx = vertex
            ? (((address >> 4) ^ (size >> 2) ^ uint32_t(fsKey) ^ uint32_t(fsKey >> 16) ^ primitive) & 255u)
            : (((address >> 4) ^ (size >> 2) ^ psAlpha ^ (psVsMask * 0x9E3779B1u) ^ primitive ^
                (shadowTwin ? 1u : 0u) ^ (wantFrac ? 2u : 0u) ^ (fullShadow * 0x101u)) & 255u);
        stageSlot = &stageFront[vertex ? 0 : 1][idx];
        if (stageSlot->shader && stageSlot->frame == frame && stageSlot->stageGen == stageGen &&
            stageSlot->address == address && stageSlot->size == size && stageSlot->salt == salt &&
            stageSlot->primitive == primitive && stageSlot->clip == clip &&
            stageSlot->shadowTwin == shadowTwin && stageSlot->fracGrid == wantFrac &&
            stageSlot->fullShadow == fullShadow &&
            (vertex ? (stageSlot->fsKey == fsKey && stageSlot->fetch == fetch)
                    : (stageSlot->extra == psAlpha && stageSlot->vsOutputMask == psVsMask &&
                       (stageSlot->fsKey != 0) == psLinked))) {
            lastVariantKey = stageSlot->variantKey;
            ++stats.lastHits;
            return stageSlot->shader;
        }
    } else {
        if (!cacheLast) { last = {}; stateMemo.reset(); }
        if (cacheLast && last.shader && last.regs == regs && last.frame == frame &&
            last.generation == stateGeneration && last.primitive == primitive && last.clip == clip &&
            last.shadowTwin == shadowTwin && last.fracGrid == wantFrac && last.fullShadow == fullShadow &&
            (vertex ? (last.fsKey == fsKey && last.fetch == fetch)
                    : (last.vsOutputMask == psVsMask && (last.fsKey != 0) == psLinked))) {
            lastVariantKey = last.variantKey;
            ++stats.lastHits;
            return last.shader;
        }
    }
    auto remember = [&](Shader* shader) {
        if (useStageFront && stageSlot) {
            *stageSlot = {frame, stageGen, vertex ? fsKey : uint64_t(psLinked ? 1 : 0), salt, lastVariantKey,
                          vertex ? fetch : nullptr, address, size, vertex ? 0u : psAlpha, primitive,
                          vertex ? 0u : psVsMask, fullShadow, clip, shadowTwin, wantFrac, shader};
        } else if (cacheLast) {
            last = {regs, vertex ? fetch : nullptr, frame, stateGeneration,
                    vertex ? fsKey : uint64_t(psLinked ? 1 : 0), lastVariantKey,
                    primitive, psVsMask, clip, shadowTwin, wantFrac, shader, fullShadow};
        }
        return shader;
    };
    if (!address || !size || size > 0x100000 || uint64_t(address) + size > 0x100000000ull) return nullptr;
    bool fracGrid = false;
    if (wantFrac) {
        fracGrid = ::gfx::area_sample::guest_taps_program(ppc_ptr(address), size).fix != ::gfx::area_sample::Fix::None;
    }
    uint64_t base = program_hash(address, size, frame) ^ (vertex ? 0x1111 : 0x2222);
    // Level 1: program, fetch shader and linkage.
    std::array<uint32_t, kLinkageWords> words;
    const size_t count = gather_linkage(regs, vertex, fetch, words.data(), clip);
    // a shadow twin's translation is keyed apart from the game's (its own linkage, variants and pipelines);
    // one the twin flag does not change aliases the game's shader below (same output)
    const uint64_t seed = base ^ (vertex ? (fsKey * 31) ^ R.vertexFormats.shader_salt() : 0) ^
                          R.vertexDiagnostics.shader_salt() ^ (shadowTwin ? 0x5AD0771300000000ull : 0) ^
                          (fracGrid ? 0xF4AC61D000000000ull : 0) ^
                          (fullShadow ? uint64_t(fullShadow) * 0xF0115AD0C3A5C85Bull : 0);
    ++stats.stateHashLookups;
    static const bool memoEnabled = [] {
        const char* value = getenv("WWHD_VK_SHADER_STATE_MEMO");
        return value && !strcmp(value,"1");
    }();
    uint64_t linkage;
    if (memoEnabled && cacheLast && stateMemo.find(vertex, words.data(), count, seed, linkage)) {
        ++stats.stateHashMemoHits;
    } else {
        stats.stateHashBytes += count * sizeof(uint32_t);
        linkage = hash_bytes(words.data(), count * sizeof(uint32_t), seed);
        if (memoEnabled && cacheLast) stateMemo.remember(vertex, words.data(), count, seed, linkage);
    }
    // Level 2: the units and exports this program uses; for a pixel shader, the inputs its
    // vertex shader does not feed.
    bool linked = false;
    const uint32_t unfed = vertex ? 0u : ps_unfed_mask(regs, linkedVs, linked);
    auto& use = program_use(linkage, vertex);
    if (use.failed) return remember(use.failed);
    if (use.known) {
        const uint64_t key = lastVariantKey = variant_hash(regs, vertex, use, linkage, linked, unfed);
        if (Shader* found = find_variant(key, vertex)) {
            ++stats.variantHits;
            if (key_verify_rate()) [[unlikely]] {
                const PsLink link = vertex ? PsLink{} : ps_link(regs, linkedVs);
                verify_key(regs, vertex, fetch, fsKey, address, size, base, key, *found, link, clip, fracGrid);
            }
            return remember(found);
        }
    }
    const PsLink link = vertex ? PsLink{} : ps_link(regs, linkedVs);
    auto started = std::chrono::steady_clock::now();
    struct CompileTimer {
        std::chrono::steady_clock::time_point start;
        ~CompileTimer() {
            ++stats.compiles;
            stats.compileNs += std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - start).count();
        }
    } timer{started};
    auto owned = std::make_unique<Shader>();
    Shader* shader = owned.get();
    shader->vertex = vertex;
    shader->shadowTwin = shadowTwin;
    shader->fracGrid = fracGrid;
    shader->fullShadow = fullShadow;
    shader->kind = gfx::program_kind(ppc_ptr(address), size, vertex);
    const bool decompiled = translate_owned(*shader, regs, vertex, fetch, address, size,
        base, true, link, frame, linkage, clip);
    if (!decompiled) {
        // Failures are per linkage: the variant words need the program's analysis.
        shader->key = shader->pipelineId = linkage ^ 0xFA17EDull;
        use.failed = shader;
        std::string{}.swap(shader->glsl);
        shaders.emplace(shader->key, std::move(owned));
        render_objects::set_shaders(shaders.size());
        // (the program's size and first words, as the decompiler reads them: a program address that points at
        // other data shows here)
        const auto* w = reinterpret_cast<const uint32_t*>(ppc_ptr(address));
        fprintf(stderr, "[vulkan] shader %08X: %s (%s program, %u bytes; words %08X %08X %08X %08X)\n", address,
                shader->error.c_str(), vertex ? "vertex" : "pixel", size, w[0], w[1], w[2], w[3]);
        return remember(shader);
    }
    // (TEST ONLY, WWHD_TEST_PS_LOD0=1: every pixel program's biased texture reads at explicit level 0, so pictures
    // can be compared without the GPU's automatic level choice: checks of batched draws)
    if (!vertex) [[unlikely]] {
        static const bool lod0 = [] { const char* e = getenv("WWHD_TEST_PS_LOD0"); return e && *e == '1'; }();
        if (lod0) {
            static const std::regex read(R"(\btexture\((\w+), (vec[234]\((?:[^()]|\([^()]*\))*\)),\s*uf_tex\d+LodBias\))");
            shader->glsl = std::regex_replace(shader->glsl, read, "textureLod($1, $2, 0.0)");
        }
    }
    // Final GLSL identity: aliasing, the SPIR-V cache and pending compiles use
    // it, so the text can be released once the compile has been requested.
    shader->sourceId = shader_source_id(shader->glsl);
    shader->spirvKey = source_cache_key(shader->glsl, vertex);
    record_shader_variant(regs, vertex, base, fsKey, shader->dec);
    // a recording replays registers only, which name the game's translation
    if (!shadowTwin) record_headstart_shader(regs, vertex, !vertex && linkedVs && linkedVs->dec);
    if (!use.known) {
        const auto& dec = *shader->dec;
        use.unitCount = uint8_t(std::clamp(int(dec.textureUnitListCount), 0, int(LATTE_NUM_MAX_TEX_UNITS)));
        for (uint32_t i = 0; i < use.unitCount; ++i)
            use.units[i] = std::min<uint8_t>(dec.textureUnitList[i], LATTE_NUM_MAX_TEX_UNITS - 1);
        use.exports = vertex ? dec.outputParameterMask : 0;
        use.streamout = vertex && dec.hasStreamoutBufferWrite;
        use.known = true;
    }
    const uint64_t key = lastVariantKey = variant_hash(regs, vertex, use, linkage, link);
    if (link.unfed) {
        static int reported = 0;
        if (reported < 20) {
            ++reported;
            ::log_msg("[vulkan] pixel shader %08X: %d inputs without a vertex shader output read their default value",
                      address, __builtin_popcount(link.unfed));
        }
    }
    stats.decompileNs += std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now()-started).count();
    if (key_verify_rate()) {
        uint64_t legacy = legacy_state_hash(regs, base, vertex, clip) ^ (vertex ? fsKey * 31 : 0) ^
                          (fracGrid ? 0xF4AC61D000000000ull : 0);
        if (vertex && mods::cemu::has_shaders())
            legacy ^= uint64_t(regs[REGADDR::PA_CL_VTE_CNTL]) * 0x9E3779B97F4A7C15ull;
        verifiedKeys.emplace(legacy, key);
    }
    // Different keys can still translate to the same shader (e.g. a PS input table entry that the
    // program does not read). Such a shader is shared, and so are its pipelines (PR #46).
    const uint64_t output = output_hash(*shader);
    for (auto [it, end] = shadersByOutput.equal_range(output); it != end; ++it)
        if (it->second->kind == shader->kind && same_output(*it->second, *shader)) {
            ++stats.variantAliases;
            free_decompiler(shader->dec);
            variants.emplace(key, it->second);
            return remember(it->second);
        }
    shader->key = key;
    shaders.emplace(key, std::move(owned));
    render_objects::set_shaders(shaders.size());  // crash logs, performance report
    variants.emplace(key, shader);
    shadersByOutput.emplace(output, shader);
    remember(shader);
    initialize_disk_cache();
    // Guest variants retain distinct metadata, but identical final GLSL shares
    // compilation even with persistence disabled. The source identity (XXH3-128
    // + length, besides the FNV key) decides sharing; the text is not kept.
    const uint64_t spirvKey = shader->spirvKey;
    auto cached=diskShaders.find(spirvKey);
    if(cached!=diskShaders.end() && cached->second.vertex==vertex && cached->second.source==shader->sourceId) {
        shader->spirvWords=cached->second.words;
        // the cached words are shared with the disk cache: strip a private copy
        if(full_precision_enabled() && shader->spirvWords) {
            auto words=std::make_shared<std::vector<uint32_t>>(*shader->spirvWords);
            note_relaxed_precision_stripped(strip_relaxed_precision(*words));
            shader->spirvWords=std::move(words);
        }
        if(cached->second.fromDisk) ++stats.diskHits;
        else ++stats.spirvReuseHits;
    } else {
        auto pending = pendingBinarySources.find(spirvKey);
        if (pending != pendingBinarySources.end() && pending->second.first == shader->sourceId)
            shader->binary = pending->second.second.lock();
        if (shader->binary) ++stats.spirvReuseHits;
        else {
            std::optional<ShaderCompileTicket> ticket;
            while (!(ticket = request_shader_compile(shader->glsl,
                vertex ? ShaderStage::Vertex : ShaderStage::Fragment, frame, key,
                async_shaders_enabled()))) {
                if (frame != ~uint64_t{0}) {
                    begin_pipeline_pending_frame();
                    present_completed_frame_while_pipeline_pending();
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            shader->binary = std::make_shared<ShaderBinary>(std::move(*ticket));
            pendingBinarySources.insert_or_assign(spirvKey,
                std::make_pair(shader->sourceId, std::weak_ptr<ShaderBinary>(shader->binary)));
        }
        if (frame == ~uint64_t{0} || !async_shaders_enabled()) {
            (void)shader_binary_words_exact(shader->binary, frame);
            publish_shader_binary(*shader, frame);
        } else pendingShaderRecords.push_back(shader);
    }
    // Stable before SPIR-V publication, and identical on cold/warm runs. Never
    // mutate a pipeline key when a pending compiler result becomes available.
    // Exact GLSL+metadata aliases above still share the same Shader object.
    // Computed from the full text, so the recorded identity is unchanged.
    shader->pipelineId = portable_output_identity(*shader);
    // The compiler job owns its own copy of the text; keep it here only for
    // the verification modes.
    if (retain_shader_source())
        shader->retainedSource = std::make_shared<const std::string>(std::move(shader->glsl));
    std::string{}.swap(shader->glsl);
    if (!shader->error.empty()) fprintf(stderr, "[vulkan] shader %08X: %s\n", address, shader->error.c_str());
    return shader;
}

const Shader* find_pipeline_shader(uint64_t pipelineId, bool vertex) {
    return resolve_pipeline_shader_identity(pipelineId, vertex, shaders, variants,
        [](const Shader& a, const Shader& b) { return same_output(a, b); });
}

namespace {
using DiskSnapshot = diskcache::Snapshot;
struct DiskSaveResult { uint64_t revision=0, bytes=0, ns=0; bool saved=false; };
std::future<DiskSaveResult> diskSaveJob;
DiskSnapshot snapshot_disk_shaders() {
    auto start=std::chrono::steady_clock::now();
    DiskSnapshot snapshot;
    snapshot.reserve(diskShaders.size());
    for(const auto& entry:diskShaders) snapshot.push_back(entry);
    stats.diskSnapshotNs+=std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now()-start).count();
    return snapshot;
}
// Worker receives only immutable owned data; no shader maps, metadata, stats,
// Vulkan objects, or renderer state are accessed from this thread.
DiskSaveResult write_shader_snapshot(DiskSnapshot snapshot,std::string path,uint64_t revision) {
    auto start=std::chrono::steady_clock::now();
    DiskSaveResult result; result.revision=revision;
    auto finish=[&] {
        result.ns=std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now()-start).count();
        return result;
    };
    std::string temporary;
    try {
        // Shared SPIR-V words are immutable; the snapshot only holds references.
        const auto bytes=diskcache::encode(snapshot,cache_fingerprint());
        if(bytes.empty()) return finish();
        std::error_code ec;
        auto parent=std::filesystem::u8path(path).parent_path();
        if(!parent.empty()) std::filesystem::create_directories(parent,ec);
        if(ec) return finish();
        FILE* file=open_atomic_temporary(path,temporary);
        if(!file) return finish();
        bool wrote=fwrite(bytes.data(),1,bytes.size(),file)==bytes.size();
        if(fclose(file)!=0) wrote=false;
        result.saved=wrote && host::replace_file(temporary,path);
        if(result.saved) result.bytes=bytes.size();
    } catch(...) { result.saved=false; }
    if(!result.saved && !temporary.empty()) { std::error_code ec; std::filesystem::remove(std::filesystem::u8path(temporary),ec); }
    return finish();
}
bool finish_disk_save(bool wait) {
    if(!diskSaveJob.valid() || (!wait && diskSaveJob.wait_for(std::chrono::seconds(0))!=std::future_status::ready))
        return false;
    try {
        auto result=diskSaveJob.get();
        stats.diskSaveNs+=result.ns;
        if(result.saved) {
            ++stats.diskSaves; stats.diskSavedBytes=result.bytes;
            diskDirty=diskRevision!=result.revision;
        } else diskDirty=true;
        return result.saved;
    } catch(...) { diskDirty=true; return false; }
}
} // namespace
bool shader_cache_dirty() { return diskDirty; }
bool save_shader_cache() {
    finish_shader_translation_worker();
    finish_shader_compiler();
    poll_shader_binaries(~uint64_t{0}, true);
    save_headstart_recording();
    // Explicit tools/shutdown contract is synchronous: join the old immutable
    // snapshot, then save any revisions compiled while that job was running.
    bool saved=finish_disk_save(true);
    if(!diskDirty || diskPath.empty()) return saved;
    try {
        auto snapshot=snapshot_disk_shaders();
        auto result=write_shader_snapshot(std::move(snapshot),diskPath,diskRevision);
        stats.diskSaveNs+=result.ns;
        if(result.saved) {
            diskDirty=false; ++stats.diskSaves; stats.diskSavedBytes=result.bytes;
        }
        return result.saved;
    } catch(...) { return false; }
}
void checkpoint_shader_cache(uint64_t frame) {
    poll_shader_binaries(frame);
    finish_disk_save(false);
    if(diskSaveJob.valid() || !diskDirty || diskPath.empty() || diskChangedFrame==~uint64_t{0} ||
       frame<diskChangedFrame || frame-diskChangedFrame<120 ||
       frame<diskAttemptFrame || frame-diskAttemptFrame<120) return;
    diskAttemptFrame=frame;
    try {
        auto snapshot=snapshot_disk_shaders();
        diskSaveJob=std::async(std::launch::async,write_shader_snapshot,
                              std::move(snapshot),diskPath,diskRevision);
    } catch(...) { /* Keep dirty for a bounded retry; cache failure is nonfatal. */ }
}

ShaderStats shader_stats() {
    ShaderStats result = stats;
    result.programs = programUses.size();
    result.shaders = shaders.size();
    result.variantKeys = variants.size();
    return result;
}

ShaderMemoryStats shader_memory_stats() {
    ShaderMemoryStats result;
    result.shaders = shaders.size();
    std::unordered_set<const void*> spirv;
    for (const auto& [key, shader] : shaders) {
        if (shader->dec && shader->dec->strBuf_shaderSource)
            result.decompilerText += shader->dec->strBuf_shaderSource->getLen();
        result.glslCapacity += shader->glsl.capacity();
        if (shader->retainedSource) result.retainedSourceCapacity += shader->retainedSource->capacity();
        result.verifyCapacity += shader->translatedGlsl.capacity();
        if (shader->spirvWords && spirv.insert(shader->spirvWords.get()).second)
            result.spirvCapacity += shader->spirvWords->capacity() * sizeof(uint32_t);
    }
    result.diskEntries = diskShaders.size();
    for (const auto& [key, shader] : diskShaders)
        if (shader.words && spirv.insert(shader.words.get()).second)
            result.diskSpirvCapacity += shader.words->capacity() * sizeof(uint32_t);
    result.pendingCompiles = pendingBinarySources.size();
    return result;
}

void pack_uniforms_into(const uint32_t* regs, const Shader& shader,
                        std::vector<uint8_t>& data, float scaleX, float scaleY,
                        float eyeOffset, float convergence, stereo::EyeRows* eyeRows) {
    if (stereo::layoutDrawDepth) eyeOffset = 0;
    const auto& offsets = shader.uniforms;
    const auto& plan = shader.uniformPlan;
    const size_t bufSize = plan.built ? size_t(plan.bufferSize)
                                      : size_t((std::max(offsets.offset_endOfBlock, 16) + 15) & ~15);
    data.resize(bufSize);
    uint8_t* dst = data.data();
    // Reused capacity may contain another shader's payload. Define every byte,
    // including gaps, padding, and remapped blocks with missing guest addresses.
    std::memset(dst, 0, bufSize);
#ifdef WWHD_DECOMP_FAST
    CHEAPIB_B1_SRC_ARM(dst, 1)
#endif
    if (!shader.dec) return;
    auto bitsf = [](uint32_t value) { float result; memcpy(&result, &value, 4); return result; };
    const uint32_t aluBase = mmSQ_ALU_CONSTANT0_0 + (shader.vertex ? 0x400 : 0);
    const uint32_t blockBase = shader.vertex ? mmSQ_VTX_UNIFORM_BLOCK_START : mmSQ_PS_UNIFORM_BLOCK_START;
    const bool stereoActive = shader.vertex && eyeOffset != 0;
#ifdef WWHD_DECOMP_FAST
    const bool fastPlan = plan.built && !stereoActive && !::cheapib::g_b1_capturing;
#else
    const bool fastPlan = plan.built && !stereoActive;
#endif
    if (fastPlan) {
        for (const auto& span : plan.regSpans)
            std::memcpy(dst + span.dstOffset, regs + aluBase + span.srcOffset, span.bytes);
        if (!plan.bufGroups.empty()) {
            const auto& decGroups = shader.dec->list_remappedUniformEntries_bufferGroups;
            for (size_t gi = 0; gi < plan.bufGroups.size(); ++gi) {
                const auto& g = plan.bufGroups[gi];
                const uint32_t address = regs[blockBase + g.bankWordOffset];
                if (!address) continue;
                const size_t blockSize = std::min<uint32_t>(regs[blockBase + g.bankWordOffset + 1] + 1, 0x10000);
                const uint8_t* submitted = gx2::submitted_uniform_block(address, uint32_t(blockSize));
                if (submitted && g.maxEntryEnd <= blockSize) {
                    const UniformCopySpan* s = plan.bufSpans.data() + g.spanStart;
                    for (uint32_t si = 0; si < g.spanCount; ++si)
                        std::memcpy(dst + s[si].dstOffset, submitted + s[si].srcOffset, s[si].bytes);
                } else if (!submitted) {
                    const UniformCopySpan* s = plan.bufSpans.data() + g.spanStart;
                    for (uint32_t si = 0; si < g.spanCount; ++si)
                        std::memcpy(dst + s[si].dstOffset, ppc_ptr(address + s[si].srcOffset), s[si].bytes);
                } else {
                    for (const auto& dg : decGroups) {
                        if (uint32_t(dg.kcacheBankIdOffset / 4) != g.bankWordOffset) continue;
                        for (const auto& entry : dg.entries) {
                            const int off = offsets.offset_remapped + entry.mappedIndexOffset;
                            if (off < 0 || size_t(off) + 16 > bufSize) continue;
                            const void* src = entry.indexOffset + 16 <= blockSize
                                ? static_cast<const void*>(submitted + entry.indexOffset)
                                : ppc_ptr(address + entry.indexOffset);
                            std::memcpy(dst + off, src, 16);
                        }
                        break;
                    }
                }
            }
        }
        if (offsets.offset_uniformRegister >= 0) {
            const size_t n = size_t(offsets.count_uniformRegister) * 16;
            if (size_t(offsets.offset_uniformRegister) + n <= bufSize)
                std::memcpy(dst + offsets.offset_uniformRegister, regs + aluBase, n);
        }
        if (offsets.offset_alphaTestRef >= 0 && size_t(offsets.offset_alphaTestRef) + 4 <= bufSize) {
            const float v = bitsf(regs[Latte::REGADDR::SX_ALPHA_REF]);
            std::memcpy(dst + offsets.offset_alphaTestRef, &v, 4);
        }
        if (offsets.offset_pointSize >= 0 && size_t(offsets.offset_pointSize) + 4 <= bufSize) {
            const float point = float(regs[Latte::REGADDR::PA_SU_POINT_SIZE] & 0xFFFF) / 8.0f;
            const float v = (point == 0 ? 0.125f : point) * scaleX;
            std::memcpy(dst + offsets.offset_pointSize, &v, 4);
        }
        if (offsets.offset_windowSpaceToClipSpaceTransform >= 0 &&
            size_t(offsets.offset_windowSpaceToClipSpaceTransform) + 8 <= bufSize) {
            const float width = 2.0f * bitsf(regs[Latte::REGADDR::PA_CL_VPORT_XSCALE]);
            const float height = -2.0f * bitsf(regs[Latte::REGADDR::PA_CL_VPORT_YSCALE]);
            const float v[2] = {width != 0 ? 2.0f / width : 0.0f, height != 0 ? 2.0f / height : 0.0f};
            std::memcpy(dst + offsets.offset_windowSpaceToClipSpaceTransform, v, 8);
        }
        if (offsets.offset_fragCoordScale >= 0 && size_t(offsets.offset_fragCoordScale) + 16 <= bufSize) {
            const float scale[4] = {scaleX != 0 ? 1.0f / scaleX : 1.0f, scaleY != 0 ? 1.0f / scaleY : 1.0f, 0, 0};
            std::memcpy(dst + offsets.offset_fragCoordScale, scale, 16);
        }
        if (plan.texScaleMask) {
            static constexpr float oneScale[2] = {1.0f, 1.0f};
            uint32_t m = plan.texScaleMask;
            while (m) {
                const int unit = __builtin_ctz(m);
                m &= m - 1;
                const int off = offsets.offset_texScale[unit];
                if (size_t(off) + 8 <= bufSize) std::memcpy(dst + off, oneScale, 8);
            }
        }
        if (plan.texLodBiasMask) [[unlikely]] {
            const bool shaderBias = ::gfx::sampler_lod_bias::mode() == ::gfx::sampler_lod_bias::Mode::Shader;
            uint32_t m = plan.texLodBiasMask;
            while (m) {
                const int unit = __builtin_ctz(m);
                m &= m - 1;
                const int off = offsets.offset_texLodBias[unit];
                if (size_t(off) + 4 > bufSize) continue;
                const uint32_t samplerId = shader.dec->textureUnitSamplerAssignment[unit];
                const float v = (shaderBias && samplerId < 18)
                    ? ::gfx::sampler_lod_bias::host(regs[Latte::REGADDR::SQ_TEX_SAMPLER_WORD0_0 + ((shader.vertex ? 18 : 0) + samplerId) * 3 + 1])
                    : 0.0f;
                std::memcpy(dst + off, &v, 4);
            }
        }
        if (!shader.vertex && plan.texSharpMask) [[unlikely]] {
            static const bool logText = std::getenv("WWHD_SHARP_TEXT_LOG") != nullptr;
            uint32_t m = plan.texSharpMask;
            while (m) {
                const int unit = __builtin_ctz(m);
                m &= m - 1;
                const int off = offsets.offset_texSharp[unit];
                if (size_t(off) + 4 > bufSize) continue;
                const uint32_t* words = regs + Latte::REGADDR::SQ_TEX_RESOURCE_WORD0_N_PS + unit * 7;
                const bool sheet = ::gfx::sharp_text::glyph_sheet(words);
                const float gain = ::gfx::sharp_text::gain(render::sharp_text(), sheet, scaleX, scaleY);
                std::memcpy(dst + off, &gain, 4);
                if (logText) {
                    static std::mutex logMutex;
                    static std::unordered_set<uint64_t> seen;
                    const uint32_t key[4] = {regs[mmSQ_PGM_START_PS], words[2], words[4], uint32_t(gain * 64.0f)};
                    std::lock_guard lock(logMutex);
                    if (seen.insert(hash_bytes(key, sizeof key)).second)
                        fprintf(stderr, "[sharp text] PS %08X tex%d %08X fmt %02X dim %u sel %03X: %s, gain %.2f\n",
                                regs[mmSQ_PGM_START_PS] << 8, unit, words[2] << 8, words[1] >> 26,
                                words[0] & 7, (words[4] >> 16) & 0xFFF, sheet ? "glyph sheet" : "not a glyph sheet", gain);
                }
            }
        }
        return;
    }
    auto copy = [&](int offset, const void* src, size_t size) {
        if (offset >= 0 && size_t(offset) + size <= bufSize) memcpy(dst + offset, src, size);
    };
    auto put = [&](int offset, float value) { copy(offset, &value, sizeof value); };
    auto projectionRow = [&](int offset, const void* bytes, size_t available) {
        if (!shader.vertex || eyeOffset == 0 || available < 64) return;
        float p[16]; memcpy(p,bytes,64);
        const float unshifted[4] = {p[0],p[1],p[2],p[3]};
        if (stereo::project_eye(p,eyeOffset,convergence)) {
            copy(offset,p,16);
            if (eyeRows && offset >= 0 && size_t(offset) + 16 <= bufSize) eyeRows->add(size_t(offset),unshifted);
        }
    };
    if (offsets.offset_remapped >= 0) {
        for (const auto& entry : shader.dec->list_remappedUniformEntries_register) {
            copy(offsets.offset_remapped + entry.mappedIndexOffset, regs + aluBase + entry.indexOffset / 4, 16);
#ifdef WWHD_DECOMP_FAST
            CHEAPIB_B1_REG(dst, uint32_t(offsets.offset_remapped + entry.mappedIndexOffset), aluBase + entry.indexOffset / 4, 4)
#endif
            if (entry.indexOffset <= 4096-64)
                projectionRow(offsets.offset_remapped+entry.mappedIndexOffset,
                    regs+aluBase+entry.indexOffset/4,4096-entry.indexOffset);
        }
        for (const auto& group : shader.dec->list_remappedUniformEntries_bufferGroups) {
            uint32_t address = regs[blockBase + group.kcacheBankIdOffset / 4];
            if (!address) continue;
            const size_t blockSize = std::min<uint32_t>(regs[blockBase+group.kcacheBankIdOffset/4+1]+1,0x10000);
            // a block of a display list: its bytes as submitted (gx2/submitted_uniforms.h); entries
            // past the block's end still read guest memory, as before
            const uint8_t* submitted = gx2::submitted_uniform_block(address, uint32_t(blockSize));
            for (const auto& entry : group.entries) {
                const void* src = submitted && entry.indexOffset + 16 <= blockSize
                    ? static_cast<const void*>(submitted + entry.indexOffset) : ppc_ptr(address + entry.indexOffset);
                copy(offsets.offset_remapped + entry.mappedIndexOffset, src, 16);
#ifdef WWHD_DECOMP_FAST
                CHEAPIB_B1_SRC(dst, uint32_t(offsets.offset_remapped + entry.mappedIndexOffset), src)  // (guest-memory reads: not noted)
                if (!(submitted && entry.indexOffset + 16 <= blockSize)) CHEAPIB_B1_GUEST(2, address, uint32_t(blockSize))
#endif
                if (entry.indexOffset < blockSize)
                    projectionRow(offsets.offset_remapped+entry.mappedIndexOffset,
                        src,blockSize-entry.indexOffset);
            }
        }
    }
    if (offsets.offset_uniformRegister >= 0) {
        copy(offsets.offset_uniformRegister, regs + aluBase, size_t(offsets.count_uniformRegister) * 16);
#ifdef WWHD_DECOMP_FAST
        if (::cheapib::g_b1_capturing)  // (per 16-byte register, so each is judged on its own)
            for (int i = 0; i < offsets.count_uniformRegister; i++)
                ::cheapib::b1_src_reg(dst, uint32_t(offsets.offset_uniformRegister + 16 * i), aluBase + 4 * i, 4);
#endif
        if (shader.vertex && eyeOffset != 0)
            stereo::project_uniform_block(dst+offsets.offset_uniformRegister,
                size_t(offsets.count_uniformRegister)*16,eyeOffset,convergence,
                nullptr,
                eyeRows,size_t(offsets.offset_uniformRegister));
    }
    if (offsets.offset_alphaTestRef >= 0) put(offsets.offset_alphaTestRef, bitsf(regs[Latte::REGADDR::SX_ALPHA_REF]));
    if (offsets.offset_pointSize >= 0) {
        float point = float(regs[Latte::REGADDR::PA_SU_POINT_SIZE] & 0xFFFF) / 8.0f;
        put(offsets.offset_pointSize, (point == 0 ? 0.125f : point) * scaleX);
    }
    if (offsets.offset_windowSpaceToClipSpaceTransform >= 0) {
        float width = 2.0f * bitsf(regs[Latte::REGADDR::PA_CL_VPORT_XSCALE]);
        float height = -2.0f * bitsf(regs[Latte::REGADDR::PA_CL_VPORT_YSCALE]);
        put(offsets.offset_windowSpaceToClipSpaceTransform, width != 0 ? 2.0f / width : 0);
        put(offsets.offset_windowSpaceToClipSpaceTransform + 4, height != 0 ? 2.0f / height : 0);
    }
    if (offsets.offset_fragCoordScale >= 0) {
        float scale[] = {scaleX != 0 ? 1.0f / scaleX : 1.0f, scaleY != 0 ? 1.0f / scaleY : 1.0f, 0, 0};
        copy(offsets.offset_fragCoordScale, scale, sizeof scale);
    }
    for (int unit = 0; unit < LATTE_NUM_MAX_TEX_UNITS; ++unit) {
        if (offsets.offset_texScale[unit] < 0) continue;
        float scale[] = {1, 1}; // Surfaces currently preserve the guest texture dimensions.
        copy(offsets.offset_texScale[unit], scale, sizeof scale);
    }
    // the sampler's LOD bias where the device can't apply it (MoltenVK; gfx/sampler_lod_bias.h)
    for (int unit = 0; unit < LATTE_NUM_MAX_TEX_UNITS; ++unit) {
        if (offsets.offset_texLodBias[unit] < 0) continue;
        const uint32_t samplerId = shader.dec->textureUnitSamplerAssignment[unit];
        const bool add = ::gfx::sampler_lod_bias::mode() == ::gfx::sampler_lod_bias::Mode::Shader && samplerId < 18;
        put(offsets.offset_texLodBias[unit],
            add ? ::gfx::sampler_lod_bias::host(regs[Latte::REGADDR::SQ_TEX_SAMPLER_WORD0_0 + ((shader.vertex ? 18 : 0) + samplerId) * 3 + 1])
                : 0.0f);
    }
    // sharper text: the target's scale for a glyph sheet (gfx/sharp_text.h)
    for (int unit = 0; !shader.vertex && unit < LATTE_NUM_MAX_TEX_UNITS; ++unit) {
        if (offsets.offset_texSharp[unit] < 0) continue;
        const uint32_t* words = regs + Latte::REGADDR::SQ_TEX_RESOURCE_WORD0_N_PS + unit * 7;
        const bool sheet = ::gfx::sharp_text::glyph_sheet(words);
        const float gain = ::gfx::sharp_text::gain(render::sharp_text(), sheet, scaleX, scaleY);
        put(offsets.offset_texSharp[unit], gain);
        static const bool logText = std::getenv("WWHD_SHARP_TEXT_LOG") != nullptr;
        if (logText) {
            static std::mutex logMutex;
            static std::unordered_set<uint64_t> seen;
            const uint32_t key[4] = {regs[mmSQ_PGM_START_PS], words[2], words[4], uint32_t(gain * 64.0f)};
            std::lock_guard lock(logMutex);
            if (seen.insert(hash_bytes(key, sizeof key)).second)
                fprintf(stderr, "[sharp text] PS %08X tex%d %08X fmt %02X dim %u sel %03X: %s, gain %.2f\n", regs[mmSQ_PGM_START_PS] << 8, unit,
                    words[2] << 8, words[1] >> 26, words[0] & 7, (words[4] >> 16) & 0xFFF, sheet ? "glyph sheet" : "not a glyph sheet", gain);
        }
    }
}

std::vector<uint8_t> pack_uniforms(const uint32_t* regs, const Shader& shader,
                                   float scaleX, float scaleY) {
    std::vector<uint8_t> data;
    pack_uniforms_into(regs, shader, data, scaleX, scaleY);
    return data;
}

void reset_shader_memoization() {
#ifdef WWHD_NATIVE_DRAW
    j3d_cache_clear();  // (its entries hold program hashes and shaders)
#endif
    stateMemo.reset();
    fetchFront = {};
    fetchFrontDirty = false;
    programHashes.clear();
    lastShaders[0] = {}; lastShaders[1] = {};
    stageFront[0] = {}; stageFront[1] = {};
}

bool translate_stages(const uint32_t* regs, LatteFetchShader* fetch, uint64_t fsKey, uint64_t frame,
                      uint64_t stateGeneration, Shader*& vs, Shader*& ps, bool shadowTwin, bool fracGrid) {
    return clip_emulation::translate_stages<Shader>([&](bool vertex, bool clipAllowed, Shader* linkedVs) {
        return translate(regs, vertex, fetch, fsKey, frame, stateGeneration, linkedVs, clipAllowed, shadowTwin, fracGrid);
    }, vs, ps);
}
uint64_t vertex_program_hash(const uint32_t* regs, uint64_t frame) {
    const uint32_t address = regs[mmSQ_PGM_START_VS] << 8, size = regs[mmSQ_PGM_START_VS + 1] << 3;
    if (!address || !size || size > 0x100000 || uint64_t(address) + size > 0x100000000ull) return 0;
    return program_hash(address, size, frame);
}
#ifdef WWHD_NATIVE_DRAW
uint64_t pixel_program_hash(const uint32_t* regs, uint64_t frame) {
    const uint32_t address = regs[mmSQ_PGM_START_PS] << 8, size = regs[mmSQ_PGM_START_PS + 1] << 3;
    if (!address || !size || size > 0x100000 || uint64_t(address) + size > 0x100000000ull) return 0;
    return program_hash(address, size, frame);
}
#endif
} // namespace gfxvk::vk
