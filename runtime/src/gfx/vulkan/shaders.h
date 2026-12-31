#pragma once
#include <cstdint>
#include <array>
#include <string>
#include <vector>
#include <memory>
#include "../shader_identity.h"
#include "shader_source.h"
#include "Cafe/HW/Latte/LegacyShaderDecompiler/LatteDecompiler.h"
namespace stereo { struct EyeRows; }

struct LatteFetchShader;
namespace gfxvk::vk {
struct DescriptorRankPlan {
    static constexpr uint8_t unused = 255;
    std::array<uint8_t, 16> blocks;
    std::array<uint8_t, LATTE_NUM_MAX_TEX_UNITS> textures;
    uint8_t support = unused, count = 0;
    bool valid = false;
    DescriptorRankPlan() { blocks.fill(unused); textures.fill(unused); }
};
DescriptorRankPlan make_descriptor_rank_plan(const LatteDecompilerShaderResourceMapping& mapping,
                                             const LatteDecompilerShader& shader);
// Pre-flattened uniform packing plan built once per Shader (avoids per-16B pointer chasing and 18-slot scans).
struct UniformCopySpan {
    uint32_t srcOffset;  // register spans: word offset from aluBase; buffer spans: byte offset into UBO
    uint32_t dstOffset;  // byte offset into support buffer
    uint32_t bytes;
};
struct UniformBufferGroupPlan {
    uint32_t bankWordOffset;  // group.kcacheBankIdOffset / 4
    uint32_t maxEntryEnd;     // max(entry.indexOffset + 16)
    uint32_t spanStart;
    uint32_t spanCount;
};
struct UniformPackPlan {
    bool built = false;
    uint32_t bufferSize = 16;
    uint16_t activeUniformBlockMask = 0;
    uint32_t texScaleMask = 0;
    uint32_t texLodBiasMask = 0;
    uint32_t texSharpMask = 0;
    std::vector<UniformCopySpan> regSpans;
    std::vector<UniformCopySpan> bufSpans;
    std::vector<UniformBufferGroupPlan> bufGroups;
};
// Metadata uses the decompiler's original binding numbers and std140 byte offsets.
// Vertex descriptors occupy set 0, pixel descriptors set 1. Device modules are
// created by the draw backend; this cache owns only translation and SPIR-V.
struct ShaderBinary;
bool shader_binary_ready(const std::shared_ptr<ShaderBinary>& binary);
std::vector<uint32_t> shader_binary_words(const std::shared_ptr<ShaderBinary>& binary);
std::vector<uint32_t> shader_binary_words_exact(const std::shared_ptr<ShaderBinary>& binary, uint64_t frame);
struct Shader {
    uint64_t key = 0;
    gfx::ProgramKind kind = gfx::ProgramKind::Other;
    uint64_t pipelineId = 0;  // portable canonical GLSL+metadata identity, stable before SPIR-V
    bool vertex = false;
    uint32_t gatherUnits = 0;  // pixel: the units it gathers from (area_sample::gathered_units)
    bool edgeBlur = false;     // pixel: the shadow mask with a twin translation, or the chain's edge-aware blur
    bool shadowTwin = false;   // pixel: translated for the shadow twins' draws (area_sample::rewrite twin)
    bool fracGrid = false;     // pixel: fractional console-grid tap variant (area_sample::rewrite fractional)
    // pixel: a lit material's reads of the light buffer at full resolution (g_fullShadowVariant), or 0
    uint32_t fullShadow = 0;
    LatteDecompilerShader* dec = nullptr;
    LatteDecompilerShaderResourceMapping mapping;
    DescriptorRankPlan descriptorRanks;
    LatteDecompilerOutputUniformOffsets uniforms;
    UniformPackPlan uniformPlan;
    SpirvWords spirvWords; // shared with the SPIR-V disk cache entry
    std::shared_ptr<ShaderBinary> binary; // CPU result; immutable metadata is already published
    std::string glsl; // Mutable translation scratch, released once the compile is requested.
    // Final GLSL identity (hash + length): aliasing, disk cache and pending
    // compilations compare this. The text itself is kept (retainedSource)
    // only in the verification modes (WWHD_VK_SHADER_KEY_VERIFY,
    // WWHD_VK_SHADER_SOURCE_VERIFY=1).
    ShaderSourceId sourceId;
    uint64_t spirvKey = 0; // disk cache / pending compilation key of the final GLSL
    ShaderSource retainedSource;
    const std::string& source_text() const { return retainedSource ? *retainedSource : glsl; }
    std::string translatedGlsl;  // verify mode only: the translation a graphics pack replaced
    std::string error;
    // depth clipping in shaders (clip_emulation.h): this stage carries the rewrite (vertex: writes the
    // clip varying, pixel: reads it and discards). Decided by the final text, so aliases agree.
    bool clipVarying = false;
    const std::vector<uint32_t>& spirv() const {
        static const std::vector<uint32_t> none;
        return spirvWords ? *spirvWords : none;
    }
    bool ready() const { return dec && (!spirv().empty() || binary) && error.empty(); }
};
// Render-thread-only lookup; recorded pipeline identity, never program hash.
const Shader* find_pipeline_shader(uint64_t pipelineId, bool vertex);
// the variant key (the identity pipeline recipes name a shader by) of the last translate() on this thread; 0 if none
uint64_t last_translated_variant_key();
void select_renderer();
// Pass the renderer frame to revalidate program bytes once per frame. Omitting
// it keeps immediate revalidation for standalone callers and shader tools.
// the vertex program's bytes hash (as the shader keys; 0 without a program), revalidated once per frame
uint64_t vertex_program_hash(const uint32_t* regs, uint64_t frame);
#ifdef WWHD_NATIVE_DRAW
uint64_t pixel_program_hash(const uint32_t* regs, uint64_t frame);  // (the same for the pixel program)
#endif
LatteFetchShader* get_fetch_shader(const uint32_t* regs, uint64_t* keyOut, uint64_t frame = ~uint64_t{0});
// linkedVs (pixel shaders): the draw's vertex shader; inputs it has no output for read the GPU's
// default value for them (SPI_PS_INPUT_CNTL DEFAULT_VAL), as constants.
// clipAllowed=false: never the depth-clipping-in-shaders variant (translate_stages' fallback).
// shadowTwin (pixel shaders): the translation for a shadow twin's draw (Shader::shadowTwin), kept apart.
// fracGrid (pixel shaders): use the general CDF console-grid tap (default true; pass false only when
// every sampled surface is proven whole-k).
Shader* translate(const uint32_t* regs, bool vertex, LatteFetchShader* fetchShader, uint64_t fsKey,
    uint64_t frame = ~uint64_t{0}, uint64_t stateGeneration = ~uint64_t{0}, const Shader* linkedVs = nullptr,
    bool clipAllowed = true, bool shadowTwin = false, bool fracGrid = true);
// A draw's vertex and pixel shader, consistent about depth clipping in shaders (panvk): when only one
// stage could take the rewrite, both come back without it (clip_emulation::translate_stages; true then).
// Its pipeline clamps depth only when both carry it (clip_emulation::pair_clips). shadowTwin/fracGrid: as translate's.
bool translate_stages(const uint32_t* regs, LatteFetchShader* fetch, uint64_t fsKey, uint64_t frame,
                      uint64_t stateGeneration, Shader*& vs, Shader*& ps, bool shadowTwin = false,
                      bool fracGrid = true);
// Set by the draw around translate_stages for a lit material that reads the light buffer (draw.cpp
// full_shadow_variant): (unit + 1) | the shadow's components << 8 |
// 1 + G's component << 16 | 1 + R's component << 20; its reads of that unit go through the full-resolution stand-in
extern uint32_t g_fullShadowVariant;
// Generation must advance for every shader-relevant register write (every register the key
// reads must be covered by gx2's shader_irrelevant()/vulkan_shader_key_mask()). Primitive
// mode is checked separately because draw submission writes it directly.
struct ShaderStats {
    uint64_t stateHashLookups = 0, stateHashMemoHits = 0, stateHashBytes = 0;
    uint64_t fetchLookups = 0, fetchLastHits = 0;
    uint64_t lookups = 0, lastHits = 0, variantHits = 0, compiles = 0, compileNs = 0;
    uint64_t decompileNs = 0, spirvCompiles = 0, spirvCompileNs = 0, diskHits = 0, spirvReuseHits = 0;
    uint64_t diskLoads = 0, diskLoadNs = 0, diskSaves = 0, diskSaveNs = 0, diskSavedBytes = 0, diskSnapshotNs = 0;
    // Narrow keys: programs = linkage keys, shaders = distinct translations, variantKeys = full
    // keys (several can share a shader: variantAliases). Verify mode (WWHD_VK_SHADER_KEY_VERIFY):
    // pre-narrowing keys checked, violations (a shared shader that would have translated
    // differently), and pre-narrowing keys that the narrow key splits.
    uint64_t programs = 0, shaders = 0, variantKeys = 0, variantAliases = 0, moduleAliases = 0;
    uint64_t verifyChecks = 0, verifyViolations = 0, verifySplitKeys = 0, verifyNs = 0;
};
ShaderStats shader_stats();
// Render-thread-only diagnostic payload/capacity counters, not total allocator heap.
// SPIR-V shared by a shader and its disk entry is counted once (spirvCapacity
// for shaders, diskSpirvCapacity for disk entries no shader uses).
struct ShaderMemoryStats {
    uint64_t shaders = 0, decompilerText = 0, glslCapacity = 0, verifyCapacity = 0;
    uint64_t spirvCapacity = 0, diskEntries = 0, diskSpirvCapacity = 0;
    uint64_t pendingCompiles = 0, retainedSourceCapacity = 0;
};
ShaderMemoryStats shader_memory_stats();
// Render-thread-only checkpoint schedules one immutable disk worker after quiet frames.
// Explicit save joins that worker and synchronously saves the latest revision.
// Disk cache retains SPIR-V only; decompiler metadata is always rebuilt safely.
void checkpoint_shader_cache(uint64_t frame);
bool shader_cache_dirty();
bool save_shader_cache();
std::vector<uint32_t> compile_compute(const std::string& source, std::string* error = nullptr);
std::vector<uint32_t> compile_glsl(const std::string& source, bool vertex, std::string* error = nullptr);
// Renderer-owned native graphics programs can use the same final-source cache as guest translations.
std::vector<uint32_t> compile_cached_glsl(const std::string& source, bool vertex, uint64_t frame, std::string* error);
// Caller-owned CPU scratch; all active bytes are freshly zeroed and packed.
// eyeRows: receives the rows the eye offset shifted (stereo_projection.h)
void pack_uniforms_into(const uint32_t* regs, const Shader& shader,
    std::vector<uint8_t>& data, float scaleX = 1.0f, float scaleY = 1.0f,
    float eyeOffset = 0, float convergence = 600, stereo::EyeRows* eyeRows = nullptr);
std::vector<uint8_t> pack_uniforms(const uint32_t* regs, const Shader& shader,
    float scaleX = 1.0f, float scaleY = 1.0f);
// After guest memory replacement and render drain; compiled variants stay alive.
void reset_shader_memoization();
} // namespace gfxvk::vk
