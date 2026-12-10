// AMD FSR 3 (fsr3.h): the passes' GLSL from the vendored files (runtime/third_party/fsr3) and their bindings from
// their SPIR-V. Without the renderer: the shader test builds and checks every pass (runtime/tools/fsr3_shaders_test.cpp).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace gfxvk::fsr3 {
enum Pass { kPrepareInputs, kLumaPyramid, kShadingChangePyramid, kShadingChange, kPrepareReactivity, kLumaInstability, kAccumulate, kPasses };
extern const char* const kPassNames[kPasses];
// the pass's GLSL: its file with the includes resolved and the options defined after #version (the SDK's permutation
// for this case: render-size motion vectors without jitter, LDR, depth not inverted; its base options; no 16-bit
// math; the downsampler's shared-memory path). The output image (`app controlled format`: a write without format
// otherwise) gets `outputFormat` (a GLSL image format: rgb10_a2, rgba8, rgba16f). Empty: a file is missing.
std::string pass_source(Pass pass, const char* outputFormat);
// a binding of a pass (descriptor set 0): its number, its kind (a VkDescriptorType: sampled image, storage image,
// sampler, or the constant buffers as dynamic uniform buffers) and the variable's name
enum : int { kSampler = 0, kSampledImage = 2, kStorageImage = 3, kConstants = 8 };  // (VK_DESCRIPTOR_TYPE_*)
struct Binding {
    uint32_t binding;
    int type;
    std::string name;
};
bool reflect(const std::vector<uint32_t>& spirv, std::vector<Binding>& out);
// what a variable of the passes names (the SDK's resource tables of fsr3upscalerDispatch); the history halves read and
// written swap each frame. kSpdMip: the downsampler's level `mip` (rw_spd_mip0..5). kUnknown: none.
enum Resource {
    kUnknown = -1, kPointSampler, kLinearSampler, kUpscalerConstants, kSpdConstants, kInputColor, kInputDepth, kInputMotion,
    kDilatedMotion, kDilatedDepth, kReconstructedDepth, kIntermediate, kLumaCurrent, kLumaPrevious, kSpdAtomic, kFrameInfo,
    kSpdMip, kSpdMips, kFarthestDepthMip1, kExposure, kShadingChangeImage, kDefaultReactivity, kAccumulationRead,
    kAccumulationWrite, kNewLocks, kDilatedReactive, kLumaHistoryRead, kLumaHistoryWrite, kUpscaledRead, kUpscaledWrite,
    kOutput, kLanczosLut
};
Resource resource_of(const std::string& name, int* mip = nullptr);
}  // namespace gfxvk::fsr3
