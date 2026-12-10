// AMD FSR 3 upscaler as temporal anti-aliasing (fsr3.h). After the SDK v1.1.4 host code
// (sdk/src/components/fsr3upscaler/ffx_fsr3upscaler.cpp: fsr3upscalerCreate, fsr3upscalerDispatch), for one case:
// render size = output size, LDR colour, depth 0 near .. 1 far (not inverted, not infinite), motion vectors at the
// render size without jitter, no reactive or transparency masks (its 1x1 defaults), no auto exposure (its default
// exposure), no sharpening. Every pass's descriptors come from its SPIR-V (the variables' names say which resource).
#include "fsr3.h"
#include "fsr3_shaders.h"

#include "backend.h"
#include "deferred_dispatch.h"
#include "shaders.h"
#include "runtime.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace gfxvk::fsr3 {
static_assert(kSampler == VK_DESCRIPTOR_TYPE_SAMPLER && kSampledImage == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE &&
                  kStorageImage == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE && kConstants == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
              "fsr3_shaders.h binding kinds");
namespace {
// an image of its own (storage, sampled, cleared, copied), in GENERAL layout for good
struct Image {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;    // all levels
    VkImageView mips[6] = {};             // level views (the downsampler's mips)
    VkFormat format = VK_FORMAT_UNDEFINED;
    uint32_t w = 0, h = 0, levels = 1;
};

// the constants (std140 as the shaders' cbFSR3Upscaler; the SDK's Fsr3UpscalerConstants)
struct Constants {
    int32_t renderSize[2], previousFrameRenderSize[2], upscaleSize[2], previousFrameUpscaleSize[2], maxRenderSize[2], maxUpscaleSize[2];
    float deviceToViewDepth[4];
    float jitterOffset[2], previousFrameJitterOffset[2], motionVectorScale[2], downscaleFactor[2], motionVectorJitterCancellation[2];
    float tanHalfFOV, jitterPhaseCount, deltaTime, deltaPreExposure, viewSpaceToMetersFactor, frameIndex;
    float velocityFactor, reactivenessScale, shadingChangeScale, accumulationAddedPerFrame, minDisocclusionAccumulation;
};
static_assert(sizeof(Constants) == 148, "cbFSR3Upscaler");
struct SpdConstants {
    uint32_t mips, numWorkGroups, workGroupOffset[2], renderSize[2];
};
constexpr uint32_t kSlot = 512;     // one frame's constants: cbFSR3Upscaler at 0, cbSPD at 256 (offsets aligned to 256 at most)
constexpr uint32_t kSlots = 16;     // frames of constants in the ring (more than the frames in flight)
constexpr uint32_t kQueryFrames = 8;

struct State {
    VkDevice device = VK_NULL_HANDLE;
    bool failed = false, logged = false;
    std::string outputFormat;
    VkFormat output = VK_FORMAT_UNDEFINED;
    // pipelines
    VkPipeline pipe[kPasses] = {};
    VkPipelineLayout layout[kPasses] = {};
    VkDescriptorSetLayout dsl[kPasses] = {};
    std::vector<Binding> bindings[kPasses];
    VkSampler point = VK_NULL_HANDLE, linear = VK_NULL_HANDLE;
    // the resources at a size (sizeW x sizeH)
    uint32_t w = 0, h = 0;
    Image accumulation[2], luma[2], intermediate, shadingChange, newLocks, upscaled[2], spdMips, farthestMip1, lumaHistory[2], spdAtomic,
        dilatedReactive, lanczos, defaultReactivity, defaultExposure, frameInfo, dilatedDepth, dilatedMotion, reconstructed, out;
    bool cleared = false;  // the one-time clears (and the 1x1 defaults) were recorded
    // descriptor sets by pass and frame parity, for these inputs
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkDescriptorSet sets[kPasses][2] = {};
    VkImageView inputs[3] = {};
    // the constants' ring
    Buffer constants;
    uint32_t slot = 0;
    Constants k{};
    uint32_t frameIndex = 0;  // the SDK's resourceFrameIndex (its parity picks the history halves)
    bool first = true;
    // GPU time (WWHD_TAA_LOG): two timestamps a frame
    VkQueryPool queries = VK_NULL_HANDLE;
    uint32_t queryFrame = 0;
    double gpuMs = 0;
    uint32_t gpuCount = 0;
} S;

VkShaderModule module_for(Pass pass) {
    const std::string src = pass_source(pass, S.outputFormat.c_str());
    std::string error;
    auto words = vk::compile_compute(src, &error);
    if (words.empty() || !error.empty()) {
        LOG("[gfx] FSR 3 %s: shader failed: %.600s", kPassNames[pass], error.c_str());
        return VK_NULL_HANDLE;
    }
    if (!reflect(words, S.bindings[pass])) {
        LOG("[gfx] FSR 3 %s: no bindings found", kPassNames[pass]);
        return VK_NULL_HANDLE;
    }
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize = words.size() * 4;
    ci.pCode = words.data();
    VkShaderModule m = VK_NULL_HANDLE;
    return vkCreateShaderModule(R.device, &ci, nullptr, &m) == VK_SUCCESS ? m : VK_NULL_HANDLE;
}

bool make_pipelines() {
    for (int p = 0; p < kPasses; p++) {
        if (S.pipe[p]) continue;
        S.bindings[p].clear();
        VkShaderModule m = module_for(Pass(p));
        if (!m) return false;
        std::vector<VkDescriptorSetLayoutBinding> b;
        for (const Binding& x : S.bindings[p]) b.push_back({x.binding, VkDescriptorType(x.type), 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        VkDescriptorSetLayoutCreateInfo dci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        dci.bindingCount = uint32_t(b.size());
        dci.pBindings = b.data();
        bool ok = vkCreateDescriptorSetLayout(R.device, &dci, nullptr, &S.dsl[p]) == VK_SUCCESS;
        VkPipelineLayoutCreateInfo lci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        lci.setLayoutCount = 1;
        lci.pSetLayouts = &S.dsl[p];
        ok = ok && vkCreatePipelineLayout(R.device, &lci, nullptr, &S.layout[p]) == VK_SUCCESS;
        VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        ci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        ci.stage.module = m;
        ci.stage.pName = "main";
        ci.layout = S.layout[p];
        ok = ok && vkCreateComputePipelines(R.device, R.pipelineCache, 1, &ci, nullptr, &S.pipe[p]) == VK_SUCCESS;
        vkDestroyShaderModule(R.device, m, nullptr);
        if (!ok) {
            LOG("[gfx] FSR 3 %s: pipeline failed", kPassNames[p]);
            S.pipe[p] = VK_NULL_HANDLE;
            return false;
        }
    }
    for (VkFilter filter : {VK_FILTER_NEAREST, VK_FILTER_LINEAR}) {
        VkSampler& s = filter == VK_FILTER_LINEAR ? S.linear : S.point;
        if (s) continue;
        VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        si.magFilter = si.minFilter = filter;
        si.mipmapMode = filter == VK_FILTER_LINEAR ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
        si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        si.maxLod = 16;
        if (vkCreateSampler(R.device, &si, nullptr, &s) != VK_SUCCESS) return false;
    }
    return true;
}

void destroy(Image& i) {
    if (!i.image) return;
    std::vector<VkImageView> views;
    if (i.view) views.push_back(i.view);
    for (VkImageView v : i.mips)
        if (v) views.push_back(v);
    defer_surface_image(i.image, i.memory, std::move(views));
    i = Image{};
}
bool create(Image& i, VkFormat format, uint32_t w, uint32_t h, uint32_t levels = 1) {
    destroy(i);
    w = w ? w : 1, h = h ? h : 1;
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = format;
    ci.extent = {w, h, 1};
    ci.mipLevels = levels;
    ci.arrayLayers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(R.device, &ci, nullptr, &i.image) != VK_SUCCESS) return false;
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(R.device, i.image, &req);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = req.size;
    ai.memoryTypeIndex = memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (vkAllocateMemory(R.device, &ai, nullptr, &i.memory) != VK_SUCCESS) {
        vkDestroyImage(R.device, i.image, nullptr);
        i.image = VK_NULL_HANDLE;
        return false;
    }
    vkBindImageMemory(R.device, i.image, i.memory, 0);
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = i.image;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = format;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, 1};
    if (vkCreateImageView(R.device, &vi, nullptr, &i.view) != VK_SUCCESS) return false;
    for (uint32_t l = 0; l < levels && l < 6; l++) {
        vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, l, 1, 0, 1};
        if (vkCreateImageView(R.device, &vi, nullptr, &i.mips[l]) != VK_SUCCESS) return false;
    }
    i.format = format, i.w = w, i.h = h, i.levels = levels;
    return true;
}
std::vector<Image*> all_images() {
    return {&S.accumulation[0], &S.accumulation[1], &S.luma[0], &S.luma[1], &S.intermediate, &S.shadingChange, &S.newLocks,
            &S.upscaled[0], &S.upscaled[1], &S.spdMips, &S.farthestMip1, &S.lumaHistory[0], &S.lumaHistory[1], &S.spdAtomic,
            &S.dilatedReactive, &S.lanczos, &S.defaultReactivity, &S.defaultExposure, &S.frameInfo, &S.dilatedDepth,
            &S.dilatedMotion, &S.reconstructed, &S.out};
}

void free_sets() {
    if (S.pool) {
        // (sets of frames still in flight: the pool goes once this submission is done)
        VkDescriptorPool pool = S.pool;
        VkDevice device = R.device;
        R.completions.push_back([pool, device] { vkDestroyDescriptorPool(device, pool, nullptr); });
    }
    S.pool = VK_NULL_HANDLE;
    std::memset(S.sets, 0, sizeof S.sets);
    std::memset(S.inputs, 0, sizeof S.inputs);
}

// the resources at w x h (the SDK's fsr3upscalerCreate and shared resources, max render = max upscale = w x h)
bool make_resources(uint32_t w, uint32_t h) {
    if (S.w == w && S.h == h && S.out.image) return true;
    free_sets();
    const uint32_t w2 = w / 2, h2 = h / 2;
    uint32_t spdLevels = 1;
    for (uint32_t m = std::max(w2, h2); m > 1; m >>= 1) spdLevels++;
    bool ok = true;
    for (int k = 0; k < 2; k++) {
        ok = ok && create(S.accumulation[k], VK_FORMAT_R8_UNORM, w, h);
        ok = ok && create(S.luma[k], VK_FORMAT_R16_SFLOAT, w, h);
        ok = ok && create(S.upscaled[k], VK_FORMAT_R16G16B16A16_SFLOAT, w, h);
        // (the SDK makes these RGBA16F; its GLSL declares the storage image rgba8, which Vulkan wants the image to be)
        ok = ok && create(S.lumaHistory[k], VK_FORMAT_R8G8B8A8_UNORM, w, h);
    }
    ok = ok && create(S.intermediate, VK_FORMAT_R16_SFLOAT, w, h);
    ok = ok && create(S.shadingChange, VK_FORMAT_R8_UNORM, w2, h2);
    ok = ok && create(S.newLocks, VK_FORMAT_R8_UNORM, w, h);
    ok = ok && create(S.spdMips, VK_FORMAT_R16G16_SFLOAT, w2, h2, std::max(spdLevels, 6u));
    ok = ok && create(S.farthestMip1, VK_FORMAT_R16_SFLOAT, w2, h2);
    ok = ok && create(S.spdAtomic, VK_FORMAT_R32_UINT, 1, 1);
    ok = ok && create(S.dilatedReactive, VK_FORMAT_R8G8B8A8_UNORM, w, h);
    ok = ok && create(S.lanczos, VK_FORMAT_R16_SNORM, 128, 1);  // (bound, not read: the reference Lanczos is used)
    ok = ok && create(S.defaultReactivity, VK_FORMAT_R8_UNORM, 1, 1);
    ok = ok && create(S.defaultExposure, VK_FORMAT_R32G32_SFLOAT, 1, 1);
    ok = ok && create(S.frameInfo, VK_FORMAT_R32G32B32A32_SFLOAT, 1, 1);
    ok = ok && create(S.dilatedDepth, VK_FORMAT_R32_SFLOAT, w, h);
    ok = ok && create(S.dilatedMotion, VK_FORMAT_R16G16_SFLOAT, w, h);
    ok = ok && create(S.reconstructed, VK_FORMAT_R32_UINT, w, h);
    ok = ok && create(S.out, S.output, w, h);
    if (!ok) {
        LOG("[gfx] FSR 3: its images (%ux%u) could not be made", w, h);
        for (Image* i : all_images()) destroy(*i);
        S.w = S.h = 0;
        return false;
    }
    S.w = w, S.h = h;
    S.cleared = false;
    S.first = true;
    return true;
}

void barrier(VkPipelineStageFlags from, VkAccessFlags fromAccess, VkPipelineStageFlags to, VkAccessFlags toAccess) {
    VkMemoryBarrier b{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    b.srcAccessMask = fromAccess;
    b.dstAccessMask = toAccess;
    record::vkCmdPipelineBarrier(command_buffer(), from, to, 0, 1, &b, 0, nullptr, 0, nullptr);
}
void clear(const Image& i, float r, float g = 0, float b = 0, float a = 0) {
    VkClearColorValue v{};
    if (i.format == VK_FORMAT_R32_UINT) {
        std::memcpy(&v.uint32[0], &r, 4);  // (the SDK's float clear of a uint image: the float's bits)
    } else {
        v.float32[0] = r, v.float32[1] = g, v.float32[2] = b, v.float32[3] = a;
    }
    const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, i.levels, 0, 1};
    record::vkCmdClearColorImage(command_buffer(), i.image, VK_IMAGE_LAYOUT_GENERAL, &v, 1, &range);
}

// the resource a pass's variable names, for frame parity `odd` (odd: luma 2 current, accumulation 2 read, ...)
struct Bound {
    const Image* image = nullptr;
    int mip = -1;
    Surface* surface = nullptr;
    int sampler = 0;  // 1 point, 2 linear
    int buffer = 0;   // 1 cbFSR3Upscaler, 2 cbSPD
};
Bound resource(const std::string& n, int odd, const Frame& f) {
    Bound r;
    int mip = 0;
    switch (resource_of(n, &mip)) {
    case kUnknown: break;
    case kPointSampler: r.sampler = 1; break;
    case kLinearSampler: r.sampler = 2; break;
    case kUpscalerConstants: r.buffer = 1; break;
    case kSpdConstants: r.buffer = 2; break;
    case kInputColor: r.surface = f.color; break;
    case kInputDepth: r.surface = f.depth; break;
    case kInputMotion: r.surface = f.motion; break;
    case kDilatedMotion: r.image = &S.dilatedMotion; break;
    case kDilatedDepth: r.image = &S.dilatedDepth; break;
    case kReconstructedDepth: r.image = &S.reconstructed; break;
    case kIntermediate: r.image = &S.intermediate; break;
    case kLumaCurrent: r.image = &S.luma[odd]; break;
    case kLumaPrevious: r.image = &S.luma[1 - odd]; break;
    case kSpdAtomic: r.image = &S.spdAtomic; break;
    case kFrameInfo: r.image = &S.frameInfo; break;
    case kSpdMip: r.image = &S.spdMips, r.mip = mip; break;
    case kSpdMips: r.image = &S.spdMips; break;
    case kFarthestDepthMip1: r.image = &S.farthestMip1; break;
    case kExposure: r.image = &S.defaultExposure; break;
    case kShadingChangeImage: r.image = &S.shadingChange; break;
    case kDefaultReactivity: r.image = &S.defaultReactivity; break;
    case kAccumulationRead: r.image = &S.accumulation[odd]; break;
    case kAccumulationWrite: r.image = &S.accumulation[1 - odd]; break;
    case kNewLocks: r.image = &S.newLocks; break;
    case kDilatedReactive: r.image = &S.dilatedReactive; break;
    case kLumaHistoryRead: r.image = &S.lumaHistory[odd]; break;
    case kLumaHistoryWrite: r.image = &S.lumaHistory[1 - odd]; break;
    case kUpscaledRead: r.image = &S.upscaled[odd]; break;
    case kUpscaledWrite: r.image = &S.upscaled[1 - odd]; break;
    case kOutput: r.image = &S.out; break;
    case kLanczosLut: r.image = &S.lanczos; break;
    }
    return r;
}

bool make_sets(const Frame& f) {
    const VkImageView inputs[3] = {f.color->view, f.depth->view, f.motion->view};
    if (S.pool && !std::memcmp(inputs, S.inputs, sizeof inputs)) return true;
    free_sets();
    VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 2 * kPasses * 16}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 2 * kPasses * 16},
                                    {VK_DESCRIPTOR_TYPE_SAMPLER, 2 * kPasses * 2}, {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 2 * kPasses * 2}};
    VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pi.maxSets = 2 * kPasses;
    pi.poolSizeCount = 4;
    pi.pPoolSizes = sizes;
    if (vkCreateDescriptorPool(R.device, &pi, nullptr, &S.pool) != VK_SUCCESS) return false;
    for (int p = 0; p < kPasses; p++)
        for (int odd = 0; odd < 2; odd++) {
            VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            ai.descriptorPool = S.pool;
            ai.descriptorSetCount = 1;
            ai.pSetLayouts = &S.dsl[p];
            if (vkAllocateDescriptorSets(R.device, &ai, &S.sets[p][odd]) != VK_SUCCESS) return false;
            const auto& bs = S.bindings[p];
            std::vector<VkDescriptorImageInfo> images(bs.size());
            std::vector<VkDescriptorBufferInfo> buffers(bs.size());
            std::vector<VkWriteDescriptorSet> writes(bs.size());
            for (size_t k = 0; k < bs.size(); k++) {
                const Bound r = resource(bs[k].name, odd, f);
                VkWriteDescriptorSet& wr = writes[k];
                wr = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
                wr.dstSet = S.sets[p][odd];
                wr.dstBinding = bs[k].binding;
                wr.descriptorCount = 1;
                wr.descriptorType = VkDescriptorType(bs[k].type);
                if (r.buffer) {
                    buffers[k] = {S.constants.buffer, 0, r.buffer == 1 ? sizeof(Constants) : sizeof(SpdConstants)};
                    wr.pBufferInfo = &buffers[k];
                } else if (r.sampler) {
                    images[k] = {r.sampler == 2 ? S.linear : S.point, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
                    wr.pImageInfo = &images[k];
                } else if (r.surface) {
                    images[k] = {VK_NULL_HANDLE, r.surface->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
                    wr.pImageInfo = &images[k];
                } else if (r.image) {
                    images[k] = {VK_NULL_HANDLE, r.mip >= 0 ? r.image->mips[r.mip] : r.image->view, VK_IMAGE_LAYOUT_GENERAL};
                    wr.pImageInfo = &images[k];
                } else {
                    LOG("[gfx] FSR 3 %s: no resource for %s", kPassNames[p], bs[k].name.c_str());
                    return false;
                }
            }
            vkUpdateDescriptorSets(R.device, uint32_t(writes.size()), writes.data(), 0, nullptr);
        }
    std::memcpy(S.inputs, inputs, sizeof inputs);
    return true;
}

void dispatch(Pass p, int odd, uint32_t x, uint32_t y, uint32_t offset) {
    VkCommandBuffer cmd = command_buffer();
    record::vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, S.pipe[p]);
    uint32_t offsets[2];
    uint32_t n = 0;
    // (dynamic offsets in binding order: the constant buffers' numbers ascend as cbFSR3Upscaler, cbSPD)
    std::vector<std::pair<uint32_t, uint32_t>> cbs;
    for (const Binding& b : S.bindings[p])
        if (b.type == kConstants) cbs.push_back({b.binding, b.name == "cbSPD" ? offset + 256 : offset});
    std::sort(cbs.begin(), cbs.end());
    for (auto& c : cbs) offsets[n++] = c.second;
    record::vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, S.layout[p], 0, 1, &S.sets[p][odd], n, offsets);
    record::vkCmdDispatch(cmd, x ? x : 1, y ? y : 1, 1);
    barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
}

void to_general(Image& i, VkImageMemoryBarrier& b) {
    b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = 0;
    b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = i.image;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, i.levels, 0, 1};
}

// GPU time of the passes (WWHD_TAA_LOG=1): read once the frame is done
void time_begin(uint32_t& q) {
    if (!S.queries) {
        if (R.properties.limits.timestampPeriod <= 0) return;
        VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
        qi.queryCount = 2 * kQueryFrames;
        if (vkCreateQueryPool(R.device, &qi, nullptr, &S.queries) != VK_SUCCESS) return;
    }
    q = (S.queryFrame++ % kQueryFrames) * 2;
    record::vkCmdResetQueryPool(command_buffer(), S.queries, q, 2);
    record::vkCmdWriteTimestamp(command_buffer(), VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, S.queries, q);
}
void time_end(uint32_t q) {
    if (!S.queries) return;
    record::vkCmdWriteTimestamp(command_buffer(), VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, S.queries, q + 1);
    VkQueryPool pool = S.queries;
    R.completions.push_back([pool, q] {
        uint64_t t[2];
        if (vkGetQueryPoolResults(R.device, pool, q, 2, sizeof t, t, 8, VK_QUERY_RESULT_64_BIT) != VK_SUCCESS || t[1] < t[0]) return;
        S.gpuMs += double(t[1] - t[0]) * R.properties.limits.timestampPeriod * 1e-6;
        if (++S.gpuCount == 120) {
            LOG("[gfx] FSR 3: %.3f ms GPU a frame (%ux%u, average of 120)", S.gpuMs / 120, S.w, S.h);
            S.gpuMs = 0, S.gpuCount = 0;
        }
    });
}
}  // namespace

bool supported() {
    // (any thread: render::taa() asks it on the game thread too; once the device is up, the answer is kept)
    static std::atomic<int> known{-1};
    if (const int k = known.load(std::memory_order_relaxed); k >= 0) return k != 0;
    if (!R.physicalDevice || !R.device) return false;
    // every format the passes use as storage must be one, and the reconstructed depth's atomics work
    static const VkFormat kStorage[] = {VK_FORMAT_R8_UNORM, VK_FORMAT_R16_SFLOAT, VK_FORMAT_R16G16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT,
                                        VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R32_UINT, VK_FORMAT_R32_SFLOAT, VK_FORMAT_R32G32B32A32_SFLOAT};
    bool ok = true;
    for (VkFormat f : kStorage) {
        VkFormatProperties p;
        vkGetPhysicalDeviceFormatProperties(R.physicalDevice, f, &p);
        ok = ok && (p.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT);
        if (f == VK_FORMAT_R32_UINT) ok = ok && (p.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_ATOMIC_BIT);
    }
    known.store(ok ? 1 : 0, std::memory_order_relaxed);
    LOG("[gfx] temporal anti-aliasing (FSR 3): %s", ok ? "available" : "not available (a storage format the passes need is missing)");
    return ok;
}

bool run(const Frame& f) {
    auto no = [](const char* why) {
        static int n = 0;
        if (n++ < 3) LOG("[gfx] temporal anti-aliasing (FSR 3) not applied: %s", why);
        return false;
    };
    if (S.device != R.device) {  // (a new device: the old objects went with it)
        S = State{};
        S.device = R.device;
    }
    if (S.failed) return false;
    if (!f.color || !f.depth || !f.motion || !f.target) return no("missing input");
    const uint32_t w = f.color->extent.width, h = f.color->extent.height;
    const VkFormat fmt = f.target->fmt.pixel;
    // (the output is written as the picture's format: the TV picture is 10-bit, A2B10G10R10)
    const char* qualifier = fmt == VK_FORMAT_A2B10G10R10_UNORM_PACK32 ? "rgb10_a2"
                          : fmt == VK_FORMAT_R8G8B8A8_UNORM            ? "rgba8"
                          : fmt == VK_FORMAT_R16G16B16A16_SFLOAT       ? "rgba16f"
                                                                       : nullptr;
    if (!qualifier) return no("the picture's format");
    if (!S.output) {
        VkFormatProperties p;
        vkGetPhysicalDeviceFormatProperties(R.physicalDevice, fmt, &p);
        if (!(p.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT)) {
            S.failed = true;
            return no("the picture's format can't be a storage image here");
        }
    }
    if (!S.output) {
        if (!supported()) {
            S.failed = true;
            return no("the device lacks a storage format the passes need");
        }
        S.output = fmt;
        S.outputFormat = qualifier;
        if (!make_pipelines()) {
            S.failed = true;
            return no("its pipelines failed");
        }
        S.constants = create_buffer(kSlot * kSlots, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                                    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if (!S.constants.mapped) {
            S.failed = true;
            return no("its constant buffer");
        }
        LOG("[gfx] temporal anti-aliasing (FSR 3): pipelines ready, output %s", qualifier);
    } else if (S.output != fmt) {
        return no("the picture's format changed");
    }
    if (!make_resources(w, h)) return no("its images");
    if (!make_sets(f)) {
        free_sets();
        return no("its descriptor sets");
    }

    end_encoder();
    uint32_t query = 0;
    static const bool timing = getenv("WWHD_TAA_LOG") && atoi(getenv("WWHD_TAA_LOG")) >= 1;
    if (timing) time_begin(query);
    // the inputs read by the passes; the result's target written by a copy
    transition_image(f.color, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
    transition_image(f.depth, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
    transition_image(f.motion, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
    VkCommandBuffer cmd = command_buffer();
    if (!S.cleared) {  // new images: to GENERAL, then the SDK's first clears and the 1x1 defaults
        const auto images = all_images();
        std::vector<VkImageMemoryBarrier> bs(images.size());
        for (size_t i = 0; i < images.size(); i++) to_general(*images[i], bs[i]);
        record::vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0,
                                     nullptr, 0, nullptr, uint32_t(bs.size()), bs.data());
        for (int k = 0; k < 2; k++) clear(S.accumulation[k], 0), clear(S.luma[k], 0), clear(S.lumaHistory[k], 0), clear(S.upscaled[k], 0);
        clear(S.lanczos, 0), clear(S.defaultReactivity, 0), clear(S.defaultExposure, 0), clear(S.spdMips, 0);
        S.cleared = true;
    }
    const int odd = S.frameIndex & 1;
    const bool reset = f.reset || S.first;
    S.first = false;

    // constants (fsr3upscalerDispatch)
    Constants& k = S.k;
    const float aspect = float(w) / float(h);
    k.previousFrameJitterOffset[0] = k.jitterOffset[0], k.previousFrameJitterOffset[1] = k.jitterOffset[1];
    k.jitterOffset[0] = f.jitterX, k.jitterOffset[1] = f.jitterY;
    k.previousFrameRenderSize[0] = k.renderSize[0], k.previousFrameRenderSize[1] = k.renderSize[1];
    k.renderSize[0] = int32_t(w), k.renderSize[1] = int32_t(h);
    k.maxRenderSize[0] = int32_t(w), k.maxRenderSize[1] = int32_t(h);
    k.tanHalfFOV = f.tanHalfY * aspect;  // (the horizontal one)
    k.viewSpaceToMetersFactor = 0.01f;   // (the game's units: centimetres)
    {  // setupDeviceDepthToViewSpaceDepthParams: not inverted, not infinite
        const float n = std::min(f.znear, f.zfar), fa = std::max(f.znear, f.zfar), q = fa / (n - fa);
        k.deviceToViewDepth[0] = -q;
        k.deviceToViewDepth[1] = q * n;
        k.deviceToViewDepth[2] = f.tanHalfY * aspect;  // 1 / a
        k.deviceToViewDepth[3] = f.tanHalfY;           // 1 / b
    }
    k.previousFrameUpscaleSize[0] = k.upscaleSize[0], k.previousFrameUpscaleSize[1] = k.upscaleSize[1];
    k.upscaleSize[0] = int32_t(w), k.upscaleSize[1] = int32_t(h);
    k.maxUpscaleSize[0] = int32_t(w), k.maxUpscaleSize[1] = int32_t(h);
    k.downscaleFactor[0] = k.downscaleFactor[1] = 1.0f;
    k.deltaPreExposure = 1.0f;
    k.motionVectorScale[0] = 1.0f / float(w), k.motionVectorScale[1] = 1.0f / float(h);  // (pixels to uv)
    k.motionVectorJitterCancellation[0] = k.motionVectorJitterCancellation[1] = 0;
    k.jitterPhaseCount = 8;  // (ffxFsr3UpscalerGetJitterPhaseCount at 1x: 8; taa.cpp's Halton sequence has 8 phases)
    k.deltaTime = std::max(0.0f, std::min(1.0f, f.frameMs / 1000.0f));
    k.frameIndex = reset ? 0.0f : k.frameIndex + 1.0f;
    k.velocityFactor = 1.0f, k.reactivenessScale = 1.0f, k.shadingChangeScale = 1.0f;
    k.accumulationAddedPerFrame = 1.0f / 3.0f, k.minDisocclusionAccumulation = -1.0f / 3.0f;
    // ffxSpdSetup over the render size, all mips
    SpdConstants spd{};
    const uint32_t gx = (w - 1) / 64 + 1, gy = (h - 1) / 64 + 1;
    spd.numWorkGroups = gx * gy;
    spd.mips = uint32_t(std::min(std::floor(std::log2(float(std::max(w, h)))), 12.0f));
    spd.renderSize[0] = w, spd.renderSize[1] = h;
    const uint32_t offset = (S.slot++ % kSlots) * kSlot;
    std::memcpy(static_cast<uint8_t*>(S.constants.mapped) + offset, &k, sizeof k);
    std::memcpy(static_cast<uint8_t*>(S.constants.mapped) + offset + 256, &spd, sizeof spd);

    // clears (on a reset: the accumulation read this frame, the luma pyramid, the frame info; every frame: the
    // reconstructed depth to far, the downsampler's counter and mips)
    barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_ACCESS_TRANSFER_WRITE_BIT);
    if (reset) {
        clear(S.accumulation[odd ? 1 : 0], 0);
        clear(S.frameInfo, -1.0f, 1.0f, 0, 0);
    }
    clear(S.reconstructed, 1.0f);
    clear(S.spdAtomic, 0);
    clear(S.spdMips, 0);
    barrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);

    const uint32_t srcX = (w + 7) / 8, srcY = (h + 7) / 8;
    dispatch(kPrepareInputs, odd, srcX, srcY, offset);
    dispatch(kLumaPyramid, odd, gx, gy, offset);
    dispatch(kShadingChangePyramid, odd, gx, gy, offset);
    dispatch(kShadingChange, odd, (uint32_t(w * 0.5f) + 7) / 8, (uint32_t(h * 0.5f) + 7) / 8, offset);
    dispatch(kPrepareReactivity, odd, srcX, srcY, offset);
    dispatch(kLumaInstability, odd, srcX, srcY, offset);
    dispatch(kAccumulate, odd, srcX, srcY, offset);
    S.frameIndex = (S.frameIndex + 1) % 16;

    // the result into the picture
    barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
    transition_image(f.target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
    VkImageCopy r{};
    r.srcSubresource = r.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    r.extent = {w, h, 1};
    record::vkCmdCopyImage(command_buffer(), S.out.image, VK_IMAGE_LAYOUT_GENERAL, f.target->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
    mark_gpu_written(f.target);
    barrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT);
    if (timing) time_end(query);
    return true;
}
}  // namespace gfxvk::fsr3
