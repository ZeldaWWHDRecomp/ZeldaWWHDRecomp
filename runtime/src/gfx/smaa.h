// SMAA, the Anti-aliasing setting's sharper choice (#1033): the reference SMAA (runtime/third_party/smaa,
// iryoku, MIT) in three passes over the TV picture's finished scene, before the HUD, where FXAA runs:
//   1. edges: colour edge detection (every channel, not luma: Wind Waker's flat cel-shaded colours often
//      meet at equal brightness, and the black outlines stay as they are) into an RG8 picture;
//   2. weights: the blending weights from the edges with the area and search textures into an RGBA8 picture;
//   3. blending: the picture blended with its neighbours by those weights, back into it (alpha kept).
// Preset High. Both renderers compile SMAA.hlsl itself: GLSL 4.5 for Vulkan (its own macros, SMAA_GLSL_4)
// and Metal Shading Language through SMAA_CUSTOM_SL with the porting macros and three textual adaptations
// (msl_source). The edge pass's `discard` (SMAA expects a stencil-cleared target) returns no edge instead,
// so the edges picture needs no clear. Texture coordinates are top-left in both renderers, as SMAA's
// precomputed textures expect (uploaded as they are).
#pragma once
#include <cstdint>
#include <string>

namespace smaa {
constexpr uint32_t kAreaWidth = 160, kAreaHeight = 560;   // RG8
constexpr uint32_t kSearchWidth = 64, kSearchHeight = 16;  // R8
const unsigned char* area_texture();    // kAreaWidth * kAreaHeight * 2 bytes, rows top to bottom
const unsigned char* search_texture();  // kSearchWidth * kSearchHeight bytes

enum Pass { kEdges = 0, kWeights = 1, kBlend = 2 };
// Vulkan (gfx/vulkan/reproj.cpp passes): GLSL 4.5 fragment shader of `pass`, the full-screen pass's `uv` in,
// its push constants' last vec4 (a) the picture's metrics (1/w, 1/h, w, h). Bindings: edges 0 colour;
// weights 0 edges, 1 area, 2 search; blending 0 colour, 1 weights. Stable for the process (pipeline keys).
const char* glsl(Pass pass);
// Metal: a library with the vertex function smaa_vs and the fragment functions smaa_edges_fs, smaa_weights_fs
// and smaa_blend_fs for a w x h picture (its metrics compiled in). Textures as in glsl().
std::string msl_source(uint32_t w, uint32_t h);
}  // namespace smaa
