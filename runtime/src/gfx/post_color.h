// Sharpening and colour saturation (#746): one step on the TV picture's finished scene, before the HUD
// (like FXAA before the HUD, #587), so the HUD and text are not touched. Both renderers draw it from the
// same shader text (WWHD_POST_COLOR_CORE, written for GLSL and MSL alike with F3 as the vector type);
// post_color::sharpen / vibrance below are the same arithmetic in C++ for the unit test.
//
// Sharpening is contrast-adaptive sharpening (CAS), after AMD FidelityFX CAS (MIT): a cross-shaped
// negative lobe around each pixel whose weight shrinks where the 3x3 neighbourhood already has little room
// left (near black, near white, at hard edges), so flat areas and strong edges do not ring. Strength 0..1
// scales the lobe linearly up to CAS's strongest (-1/5); the result stays within the neighbourhood's own
// range (no halos, never outside 0..1 for a 0..1 picture). Values above 1 (an HDR-range surface) are left
// as they are.
//
// Colour saturation: 1 the original, 0 grey, 2 twice. Above 1 it is a vibrance: colours that are already
// strong gain less than pale ones, and the boost stops where a channel would leave the picture's range
// (the hue and brightness, Rec. 709 luma, are kept), so it never clips. Below 1 it mixes towards grey.
//
// The step works on the game's own picture, before the window composition turns it into HDR (scRGB or
// HDR10): in HDR the HDR mapping sees an already sharpened, in-range SDR picture, as in SDR.
#pragma once
#include <algorithm>
#include <cmath>

namespace post_color {
constexpr float kVivid = 1.3f;       // the "Vivid" preset: colour saturation 130%
constexpr float kMaxVibrance = 2.0f;  // 200%
constexpr float kLobe = 0.2f;         // CAS's strongest lobe (sharpness 1: -1/5)
inline float clamp_sharpen(float v) { return std::isfinite(v) ? std::clamp(v, 0.0f, 1.0f) : 0.0f; }
inline float clamp_vibrance(float v) { return std::isfinite(v) ? std::clamp(v, 0.0f, kMaxVibrance) : 1.0f; }
inline bool sharpen_on(float s) { return s >= 0.005f; }
inline bool vibrance_on(float v) { return std::fabs(v - 1.0f) >= 0.005f; }

// ---------------------------------------------------------------- C++ reference (tests)
struct RGB { float r, g, b; };
inline float min3(RGB c) { return std::min(c.r, std::min(c.g, c.b)); }
inline float max3(RGB c) { return std::max(c.r, std::max(c.g, c.b)); }
// n: the 3x3 neighbourhood row by row (n[4] the pixel), s the strength 0..1
inline RGB sharpen(const RGB n[9], float s) {
    auto ch = [&](float RGB::*m) {
        const float a = n[0].*m, b = n[1].*m, c = n[2].*m, d = n[3].*m, e = n[4].*m, f = n[5].*m, g = n[6].*m, h = n[7].*m,
                    i = n[8].*m;
        const float mnCross = std::min({d, e, f, b, h}), mxCross = std::max({d, e, f, b, h});
        const float mnAll = std::min({mnCross, a, c, g, i}), mxAll = std::max({mxCross, a, c, g, i});
        const float mn = mnCross + mnAll, mx = mxCross + mxAll;
        float amp = std::clamp(std::min(mn, 2.0f - mx) / std::max(mx, 1.0f / 65536.0f), 0.0f, 1.0f);
        amp = std::sqrt(amp);
        const float w = amp * (-kLobe * s);
        const float r = (b * w + d * w + f * w + h * w + e) / (1.0f + 4.0f * w);
        return std::clamp(r, mnAll, mxAll);
    };
    return {ch(&RGB::r), ch(&RGB::g), ch(&RGB::b)};
}
inline RGB vibrance(RGB c, float v) {
    const float y = c.r * 0.2126f + c.g * 0.7152f + c.b * 0.0722f;
    const float sat = std::clamp(max3(c) - min3(c), 0.0f, 1.0f);
    float t = v <= 1.0f ? v : 1.0f + (v - 1.0f) * (1.0f - 0.5f * sat);
    if (t > 1.0f) {
        const float top = std::max(1.0f, max3(c));
        float lim = 1e6f;
        for (float x : {c.r, c.g, c.b}) {
            const float d = x - y;
            if (d > 1e-6f) lim = std::min(lim, (top - y) / d);
            else if (d < -1e-6f) lim = std::min(lim, y / -d);
        }
        t = std::max(1.0f, std::min(t, lim));
    }
    return {y + (c.r - y) * t, y + (c.g - y) * t, y + (c.b - y) * t};
}
}  // namespace post_color

// ---------------------------------------------------------------- shader text (GLSL and MSL)
// Needs F3 defined as the 3-vector type (vec3 / float3) before it. post_sharpen(a..i, s): the 3x3
// neighbourhood row by row, e the pixel; post_vibrance(c, v).
#define WWHD_POST_COLOR_CORE R"shader(
F3 post_sharpen(F3 a, F3 b, F3 c, F3 d, F3 e, F3 f, F3 g, F3 h, F3 i, float s) {
 F3 mnCross = min(min(min(d, e), min(f, b)), h), mxCross = max(max(max(d, e), max(f, b)), h);
 F3 mnAll = min(mnCross, min(min(a, c), min(g, i))), mxAll = max(mxCross, max(max(a, c), max(g, i)));
 F3 mn = mnCross + mnAll, mx = mxCross + mxAll;
 F3 amp = sqrt(clamp(min(mn, F3(2.0) - mx) / max(mx, F3(1.0 / 65536.0)), F3(0.0), F3(1.0)));
 F3 w = amp * (-0.2 * s);
 F3 r = (b * w + d * w + f * w + h * w + e) / (F3(1.0) + 4.0 * w);
 return clamp(r, mnAll, mxAll);
}
F3 post_vibrance(F3 c, float v) {
 float y = dot(c, F3(0.2126, 0.7152, 0.0722));
 float top = max(max(c.x, c.y), c.z), sat = clamp(top - min(min(c.x, c.y), c.z), 0.0, 1.0);
 float t = v <= 1.0 ? v : 1.0 + (v - 1.0) * (1.0 - 0.5 * sat);
 if (t > 1.0) {
  top = max(1.0, top);
  F3 d = c - F3(y);
  F3 up = step(F3(1e-6), d), dn = step(F3(1e-6), -d);
  F3 lims = up * ((F3(top) - F3(y)) / max(d, F3(1e-6))) + dn * (F3(y) / max(-d, F3(1e-6))) + (F3(1.0) - up - dn) * 1e6;
  t = max(1.0, min(t, min(min(lims.x, lims.y), lims.z)));
 }
 return F3(y) + (c - F3(y)) * t;
}
)shader"

// the whole fragment shader for Vulkan (gfx/vulkan/reproj.cpp kPostColor): the push constants' a.x the
// strength (0: none), a.y the saturation (1: unchanged); `image` a copy of the picture, the same size as the
// target; alpha as it was
#define WWHD_POST_COLOR_GLSL R"glsl(#version 450
layout(set=0,binding=0) uniform sampler2D image;
layout(push_constant) uniform P { vec4 r0; vec4 r1; vec4 r2; vec4 t; vec4 z; vec4 rect; vec4 a; } p;
layout(location=0) in vec2 uv;
layout(location=0) out vec4 result;
#define F3 vec3
)glsl" WWHD_POST_COLOR_CORE R"glsl(
vec3 texel(ivec2 at, ivec2 hi) { return texelFetch(image, clamp(at, ivec2(0), hi), 0).rgb; }
void main() {
 ivec2 at = ivec2(gl_FragCoord.xy), hi = textureSize(image, 0) - 1;
 vec4 m = texelFetch(image, clamp(at, ivec2(0), hi), 0);
 vec3 c = m.rgb;
 if (p.a.x > 0.0)
  c = post_sharpen(texel(at + ivec2(-1, -1), hi), texel(at + ivec2(0, -1), hi), texel(at + ivec2(1, -1), hi),
                   texel(at + ivec2(-1, 0), hi), c, texel(at + ivec2(1, 0), hi),
                   texel(at + ivec2(-1, 1), hi), texel(at + ivec2(0, 1), hi), texel(at + ivec2(1, 1), hi), p.a.x);
 if (p.a.y != 1.0) c = post_vibrance(c, p.a.y);
 result = vec4(c, m.a);
}
)glsl"

// the Metal fragment function post_color_fs (gfx/display.mm kPresentShader, which declares VOut with its
// [[position]] pos): buffer 0 k.x the strength, k.y the saturation; as the GLSL above
#define WWHD_POST_COLOR_MSL R"msl(
#define F3 float3
)msl" WWHD_POST_COLOR_CORE R"msl(
#undef F3
static float3 post_texel(texture2d<float> t, int2 at, int2 hi) { return t.read(uint2(clamp(at, int2(0), hi))).rgb; }
fragment float4 post_color_fs(VOut in [[stage_in]], texture2d<float> tex [[texture(0)]], constant float2& k [[buffer(0)]]) {
    int2 at = int2(in.pos.xy), hi = int2(tex.get_width(), tex.get_height()) - 1;
    float4 m = tex.read(uint2(clamp(at, int2(0), hi)));
    float3 c = m.rgb;
    if (k.x > 0.0)
        c = post_sharpen(post_texel(tex, at + int2(-1, -1), hi), post_texel(tex, at + int2(0, -1), hi),
                         post_texel(tex, at + int2(1, -1), hi), post_texel(tex, at + int2(-1, 0), hi), c,
                         post_texel(tex, at + int2(1, 0), hi), post_texel(tex, at + int2(-1, 1), hi),
                         post_texel(tex, at + int2(0, 1), hi), post_texel(tex, at + int2(1, 1), hi), k.x);
    if (k.y != 1.0) c = post_vibrance(c, k.y);
    return float4(c, m.a);
}
)msl"
