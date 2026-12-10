# SMAA (vendored)

Subpixel Morphological Antialiasing by Jorge Jimenez, Jose I. Echevarria, Belen Masia, Fernando Navarro and
Diego Gutierrez (MIT, LICENSE.txt), from https://github.com/iryoku/smaa at commit
71c806a838bdd7d517df19192a20f0c61b3ca29d (2013-11-06), unchanged:

- `SMAA.hlsl`: the shader (the port compiles it as GLSL for Vulkan and as Metal Shading Language with
  `SMAA_CUSTOM_SL`; runtime/src/gfx/smaa.cpp builds both sources from it).
- `AreaTex.h`, `SearchTex.h`: the precomputed area and search textures (160x560 RG8, 64x16 R8).

`smaa_source.inc` is SMAA.hlsl as C++ string pieces (ASCII: the Latin-1 characters of three comments become "?"), written by `tools/smaa_embed.py` (run it again after
replacing SMAA.hlsl). Used by the Anti-aliasing setting's SMAA choice (#1033).
