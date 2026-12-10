# AMD FidelityFX Super Resolution 3 upscaler (vendored shaders)

The FSR 3.1 upscaler's GLSL from the AMD FidelityFX SDK v1.1.4 (MIT, LICENSE.txt),
https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK at commit
c6efa6bf7f2027b3ec94f28578bb5965eabb9e55 (tag v1.1.4), unchanged:

- `gpu/`: from `sdk/include/FidelityFX/gpu/`: the core headers (`ffx_common_types.h`, `ffx_core.h`,
  `ffx_core_glsl.h`, `ffx_core_gpu_common.h`, `ffx_core_gpu_common_half.h`, `ffx_core_portability.h`),
  `spd/ffx_spd.h` (the single-pass downsampler the luma pyramids use) and the upscaler's
  `fsr3upscaler/ffx_fsr3upscaler_*.h` (all but the debug view and RCAS ones, which the port does not use).
- `shaders/`: from `sdk/src/backends/vk/shaders/fsr3upscaler/`: the seven passes the upscaler dispatches
  without sharpening (prepare inputs, luma pyramid, shading change pyramid, shading change, prepare
  reactivity, luma instability, accumulate).

Nothing else of the SDK is used: no prebuilt shader blobs, libraries or DLLs, none of its tools or build
scripts. The port compiles the passes at run time with its own glslang (Vulkan renderer,
runtime/src/gfx/vulkan/fsr3.cpp), resolving their `#include`s from these files, and drives them with its
own small host code there, written after the SDK's `ffx_fsr3upscaler.cpp` of the same commit (the
resources, constants and dispatch order).

`fsr3_sources.inc` is these files as C++ string pieces, written by `tools/fsr3_embed.py` (run it again
after replacing a file). Used by the Anti-aliasing setting's "Temporal (experimental)" choice on the
Vulkan renderer (#1033).
