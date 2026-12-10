// AMD FSR 3: the passes' GLSL and bindings (fsr3_shaders.h).
#include "fsr3_shaders.h"

#include <map>

namespace gfxvk::fsr3 {
namespace {
// the vendored files (runtime/third_party/fsr3, tools/fsr3_embed.py): path relative to gpu/ (or shaders/<name>), piece
struct Piece {
    const char* path;
    const char* text;
};
const Piece kPieces[] = {
#include "../../../third_party/fsr3/fsr3_sources.inc"
};
const std::string* file(const std::string& path) {
    static const std::map<std::string, std::string> files = [] {
        std::map<std::string, std::string> m;
        for (const Piece& p : kPieces) m[p.path] += p.text;
        return m;
    }();
    auto it = files.find(path);
    return it == files.end() ? nullptr : &it->second;
}
// `#include "x"` lines replaced by the file (relative to the including file's folder, else to gpu/), each once
// (they are all include-guarded); files the port does not vendor (the HLSL/CPU cores, FSR 1) are only included
// under conditions that are off here
void inline_includes(const std::string& text, const std::string& dir, std::vector<std::string>& seen, std::string& out) {
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(at, end - at);
        at = end + 1;
        size_t p = line.find_first_not_of(" \t");
        if (p != std::string::npos && line.compare(p, 8, "#include") == 0) {
            const size_t q0 = line.find('"', p), q1 = q0 == std::string::npos ? q0 : line.find('"', q0 + 1);
            if (q1 != std::string::npos) {
                const std::string name = line.substr(q0 + 1, q1 - q0 - 1);
                std::string path = dir.empty() ? name : dir + "/" + name;
                const std::string* f = file(path);
                if (!f) f = file(path = name);
                if (!f) {
                    out += "// (not vendored) " + name + "\n";
                    continue;
                }
                bool again = false;
                for (const auto& s : seen) again |= s == path;
                if (again) continue;
                seen.push_back(path);
                const size_t slash = path.rfind('/');
                inline_includes(*f, slash == std::string::npos ? "" : path.substr(0, slash), seen, out);
                continue;
            }
        }
        if (line.find("GL_GOOGLE_include_directive") != std::string::npos) continue;
        out += line;
        out += '\n';
    }
}
}  // namespace

const char* const kPassNames[kPasses] = {"prepare_inputs", "luma_pyramid", "shading_change_pyramid", "shading_change",
                                         "prepare_reactivity", "luma_instability", "accumulate"};

std::string pass_source(Pass pass, const char* outputFormat) {
    const std::string* f = file(std::string("shaders/ffx_fsr3upscaler_") + kPassNames[pass] + "_pass.glsl");
    if (!f) return {};
    std::vector<std::string> seen;
    std::string text;
    inline_includes(*f, "", seen, text);
    static const char* const kDefines =
        "#define FFX_GPU 1\n#define FFX_GLSL 1\n#define FFX_HALF 0\n#define FFX_SPD_NO_WAVE_OPERATIONS 1\n"
        "#define FFX_FSR3UPSCALER_OPTION_UPSAMPLE_SAMPLERS_USE_DATA_HALF 0\n"
        "#define FFX_FSR3UPSCALER_OPTION_ACCUMULATE_SAMPLERS_USE_DATA_HALF 0\n"
        "#define FFX_FSR3UPSCALER_OPTION_REPROJECT_SAMPLERS_USE_DATA_HALF 1\n"
        "#define FFX_FSR3UPSCALER_OPTION_POSTPROCESSLOCKSTATUS_SAMPLERS_USE_DATA_HALF 0\n"
        "#define FFX_FSR3UPSCALER_OPTION_UPSAMPLE_USE_LANCZOS_TYPE 2\n"
        "#define FFX_FSR3UPSCALER_OPTION_REPROJECT_USE_LANCZOS_TYPE 0\n"
        "#define FFX_FSR3UPSCALER_OPTION_HDR_COLOR_INPUT 0\n"
        "#define FFX_FSR3UPSCALER_OPTION_LOW_RESOLUTION_MOTION_VECTORS 1\n"
        "#define FFX_FSR3UPSCALER_OPTION_JITTERED_MOTION_VECTORS 0\n"
        "#define FFX_FSR3UPSCALER_OPTION_INVERTED_DEPTH 0\n"
        "#define FFX_FSR3UPSCALER_OPTION_APPLY_SHARPENING 0\n";
    const size_t version = text.find("#version");
    if (version == std::string::npos) return {};
    text.insert(text.find('\n', version) + 1, kDefines);
    const std::string from = "/* app controlled format */)";
    if (const size_t at = text.find(from); at != std::string::npos) text.replace(at, from.size(), std::string(", ") + outputFormat + ")");
    return text;
}

bool reflect(const std::vector<uint32_t>& words, std::vector<Binding>& out) {
    if (words.size() < 5) return false;
    std::map<uint32_t, std::string> names;
    std::map<uint32_t, uint32_t> bindings, imageSampled, pointee, pointerClass;
    std::map<uint32_t, int> kinds;  // 1 image, 2 sampler, 3 struct
    std::vector<std::pair<uint32_t, uint32_t>> variables;  // (type, id)
    for (size_t i = 5; i < words.size();) {
        const uint32_t op = words[i] & 0xFFFF, n = words[i] >> 16;
        if (!n || i + n > words.size()) return false;
        const uint32_t* w = &words[i];
        switch (op) {
        case 5: names[w[1]] = reinterpret_cast<const char*>(&w[2]); break;           // OpName
        case 71: if (n >= 4 && w[2] == 33) bindings[w[1]] = w[3]; break;             // OpDecorate Binding
        case 25: kinds[w[1]] = 1, imageSampled[w[1]] = w[7]; break;                  // OpTypeImage
        case 26: kinds[w[1]] = 2; break;                                             // OpTypeSampler
        case 30: kinds[w[1]] = 3; break;                                             // OpTypeStruct
        case 32: pointerClass[w[1]] = w[2], pointee[w[1]] = w[3]; break;             // OpTypePointer
        case 59: variables.push_back({w[1], w[2]}); break;                           // OpVariable
        }
        i += n;
    }
    for (auto [type, id] : variables) {
        auto b = bindings.find(id);
        if (b == bindings.end()) continue;
        const uint32_t t = pointee[type];
        int kind;
        switch (kinds[t]) {
        case 1: kind = imageSampled[t] == 2 ? kStorageImage : kSampledImage; break;
        case 2: kind = kSampler; break;
        case 3: kind = kConstants; break;
        default: return false;
        }
        out.push_back({b->second, kind, names[id]});
    }
    return !out.empty();
}
Resource resource_of(const std::string& n, int* mip) {
    static const std::map<std::string, Resource> names = {
        {"s_PointClamp", kPointSampler}, {"s_LinearClamp", kLinearSampler}, {"cbFSR3Upscaler", kUpscalerConstants},
        {"cbSPD", kSpdConstants}, {"r_input_color_jittered", kInputColor}, {"r_input_depth", kInputDepth},
        {"r_input_motion_vectors", kInputMotion}, {"r_dilated_motion_vectors", kDilatedMotion},
        {"rw_dilated_motion_vectors", kDilatedMotion}, {"r_dilated_depth", kDilatedDepth}, {"rw_dilated_depth", kDilatedDepth},
        {"r_reconstructed_previous_nearest_depth", kReconstructedDepth},
        {"rw_reconstructed_previous_nearest_depth", kReconstructedDepth},
        // (the farthest depth and the luma instability share one image, as in the SDK)
        {"r_farthest_depth", kIntermediate}, {"rw_farthest_depth", kIntermediate}, {"r_luma_instability", kIntermediate},
        {"rw_luma_instability", kIntermediate}, {"r_current_luma", kLumaCurrent}, {"rw_current_luma", kLumaCurrent},
        {"r_previous_luma", kLumaPrevious}, {"rw_spd_global_atomic", kSpdAtomic}, {"r_frame_info", kFrameInfo},
        {"rw_frame_info", kFrameInfo}, {"r_spd_mips", kSpdMips}, {"r_farthest_depth_mip1", kFarthestDepthMip1},
        {"rw_farthest_depth_mip1", kFarthestDepthMip1}, {"r_input_exposure", kExposure}, {"r_shading_change", kShadingChangeImage},
        {"rw_shading_change", kShadingChangeImage}, {"r_reactive_mask", kDefaultReactivity},
        {"r_transparency_and_composition_mask", kDefaultReactivity}, {"r_accumulation", kAccumulationRead},
        {"rw_accumulation", kAccumulationWrite}, {"r_new_locks", kNewLocks}, {"rw_new_locks", kNewLocks},
        {"r_dilated_reactive_masks", kDilatedReactive}, {"rw_dilated_reactive_masks", kDilatedReactive},
        {"r_luma_history", kLumaHistoryRead}, {"rw_luma_history", kLumaHistoryWrite},
        {"r_internal_upscaled_color", kUpscaledRead}, {"rw_internal_upscaled_color", kUpscaledWrite},
        {"rw_upscaled_output", kOutput}, {"r_lanczos_lut", kLanczosLut}};
    if (n.size() == 11 && n.compare(0, 10, "rw_spd_mip") == 0 && n[10] >= '0' && n[10] <= '5') {
        if (mip) *mip = n[10] - '0';
        return kSpdMip;
    }
    auto it = names.find(n);
    return it == names.end() ? kUnknown : it->second;
}
}  // namespace gfxvk::fsr3
