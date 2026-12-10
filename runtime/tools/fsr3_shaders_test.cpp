// The vendored FSR 3 passes (runtime/third_party/fsr3, gfx/vulkan/fsr3_shaders.h) build with the port's glslang, and
// every variable they bind is one the driver (fsr3.cpp) knows: a vendored file replaced or a pass changed upstream
// shows here, not as a black picture.
#include "gfx/vulkan/fsr3_shaders.h"
#include "gfx/vulkan/shader_compiler.h"

#include <cstdio>
#include <set>

using namespace gfxvk;

int main() {
    int failed = 0;
    for (int p = 0; p < fsr3::kPasses; p++) {
        const char* name = fsr3::kPassNames[p];
        for (const char* format : {"rgb10_a2", "rgba8", "rgba16f"}) {
            const std::string src = fsr3::pass_source(fsr3::Pass(p), format);
            if (src.empty() || src.find("#include") != std::string::npos) {
                std::printf("%s: source missing or an include left\n", name);
                failed++;
                continue;
            }
            const auto result = vk::compile_shader(src, vk::ShaderStage::Compute, 0, 0, {}, false);
            if (result.words.empty() || !result.error.empty()) {
                std::printf("%s (%s): %.800s\n", name, format, result.error.c_str());
                failed++;
                continue;
            }
            std::vector<fsr3::Binding> bindings;
            if (!fsr3::reflect(result.words, bindings)) {
                std::printf("%s: no bindings\n", name);
                failed++;
                continue;
            }
            std::set<uint32_t> numbers;
            for (const auto& b : bindings) {
                if (fsr3::resource_of(b.name) == fsr3::kUnknown) {
                    std::printf("%s: %s (binding %u) is no resource the driver binds\n", name, b.name.c_str(), b.binding);
                    failed++;
                }
                if (!numbers.insert(b.binding).second) {
                    std::printf("%s: binding %u twice\n", name, b.binding);
                    failed++;
                }
            }
            if (std::string(format) == "rgb10_a2")  // (once per pass)
                std::printf("%s: %zu bindings, %zu SPIR-V words\n", name, bindings.size(), result.words.size());
        }
    }
    std::printf(failed ? "fsr3 shaders: %d FAILED\n" : "fsr3 shaders: all passes build\n", failed);
    return failed ? 1 : 0;
}
