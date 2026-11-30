// Tests for gfx/area_sample.h: the shadow mask's gather spacing on upscaled depth (issue #135) and
// the source rewrites both renderers apply.
#include "gfx/area_sample.h"
#include "gfx/shader_identity.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace gfx::area_sample;

namespace {
struct V3 { double x, y, z; };
V3 sub(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 norm(V3 a) { double l = std::sqrt(dot(a, a)); return {a.x / l, a.y / l, a.z / l}; }

// The shadow mask's model: a view ray per screen position (ndc u, v), scaled by the depth read for
// it. The scene is the plane dot(n, p) = c; `depth_at` is what the depth buffer holds at (u, v).
constexpr double kTanX = 1.0264, kTanY = 0.5774;  // the game's values (PS uniform 0.zw)
V3 ray(double u, double v) { return {u * kTanX, v * kTanY, -1.0}; }
double depth_at(V3 n, double c, double u, double v) { return c / dot(n, ray(u, v)); }
V3 at(double u, double v, double t) { V3 r = ray(u, v); return {r.x * t, r.y * t, r.z * t}; }

// The normal the shader rebuilds at (u, v) with the depth buffer `scale` times the guest's 1280x720:
// the gather returns texels 1/scale guest texels apart; the offset rays are one guest texel out
// (as the vertex shader passes them) or moved by gather_ray (the fix).
V3 rebuilt_normal(V3 n, double c, double u, double v, float scale, bool fixed) {
    const double du = 2.0 / 1280, dv = 2.0 / 720;
    const double tu = du / scale, tv = dv / scale;  // where the gathered texels are
    Ray centre{(float)u, (float)v, 0, 0}, rx{(float)(u + du), (float)v, 0, 0}, ry{(float)u, (float)(v + dv), 0, 0};
    if (fixed) {
        rx = gather_ray(centre, rx, scale, scale);
        ry = gather_ray(centre, ry, scale, scale);
    }
    V3 p0 = at(u, v, depth_at(n, c, u, v));
    V3 px = at(rx.x, rx.y, depth_at(n, c, u + tu, v));
    V3 py = at(ry.x, ry.y, depth_at(n, c, u, v + tv));
    V3 r = norm(cross(sub(px, p0), sub(py, p0)));
    return dot(r, n) < 0 ? V3{-r.x, -r.y, -r.z} : r;
}

double angle_deg(V3 a, V3 b) { return std::acos(std::fmin(1.0, std::fabs(dot(norm(a), norm(b))))) * 180.0 / M_PI; }

void test_gather_ray_math() {
    // scale 1: the console's rays, untouched
    Ray c{0.1f, 0.2f, 3, 4}, r{0.3f, 0.5f, 7, 8};
    Ray same = gather_ray(c, r, 1.0f, 1.0f);
    assert(same.x == r.x && same.y == r.y && same.z == r.z && same.w == r.w);
    // scaled: the offset shrinks by the factor per axis, z/w kept
    Ray k = gather_ray(c, r, 2.0f, 4.0f);
    assert(std::fabs(k.x - 0.2f) < 1e-6f && std::fabs(k.y - 0.275f) < 1e-6f && k.z == 7 && k.w == 8);

    // a pier floor seen from a camera above it, tilted and turned: the rebuilt normal must be the
    // floor's at every scale once the rays follow the gather; without the fix it leans towards the
    // camera by an amount that grows with the scale (the issue)
    const V3 floors[] = {norm({0.0, 0.8, 0.6}), norm({0.4, 0.7, 0.3}), norm({-0.5, 0.6, 0.2})};
    for (V3 n : floors) {
        const double c = -dot(n, V3{0, 0, -600});  // through a point 600 units in front of the camera
        for (float scale : {1.0f, 1.5f, 2.0f, 3.0f}) {
            for (double u : {-0.4, 0.0, 0.3}) {
                for (double v : {-0.3, -0.1}) {
                    double fixedErr = angle_deg(rebuilt_normal(n, c, u, v, scale, true), n);
                    double bugErr = angle_deg(rebuilt_normal(n, c, u, v, scale, false), n);
                    assert(fixedErr < 0.05);
                    if (scale == 1.0f) assert(bugErr < 0.05);
                    else assert(bugErr > 1.0);
                }
            }
        }
    }
}

// what the decompiler emits for the shadow mask's inputs, cut down
const char* kMslSrc =
    "struct SupportBuffer { int4 remapped[20]; float2 tex0Scale; };\n"
    "fragment FragmentOut main0(FragmentIn in [[stage_in]]) {\n"
    "int4 R0i = int4(0);\nint4 R1i = int4(0);\nint4 R2i = int4(0);\nint4 R3i = int4(0);\n"
    "R0i = as_type<int4>(in.passParameterSem0);\n"
    "R1i = as_type<int4>(in.passParameterSem1);\n"
    "R2i = as_type<int4>(in.passParameterSem2);\n"
    "R3i = as_type<int4>(in.passParameterSem3);\n"
    "R4i.xyzw = as_type<int4>(tex0.gather(samplr0, float2(0.0001) + float2(as_type<float>(R3i.x),as_type<float>(R3i.y))).xyzw);\n"
    "}\n";
const char* kGlslSrc =
    "layout(location = 0) in vec4 passParameterSem0;\nlayout(location = 1) in vec4 passParameterSem1;\n"
    "layout(location = 2) in vec4 passParameterSem2;\nlayout(location = 3) in vec4 passParameterSem3;\n"
    "uniform vec2 uf_tex0Scale;\n"
    "void main()\n{\nivec4 R0i = ivec4(0);\nivec4 R1i = ivec4(0);\nivec4 R2i = ivec4(0);\n"
    "R0i = floatBitsToInt(passParameterSem0);\n"
    "R1i = floatBitsToInt(passParameterSem1);\n"
    "R2i = floatBitsToInt(passParameterSem2);\n"
    "R3i = floatBitsToInt(passParameterSem3);\n"
    "}\n";

void test_rewrite_gather_rays() {
    const Program shadow{1u, Fix::GatherRays};
    std::string msl = kMslSrc;
    assert(rewrite(msl, shadow, true) == 2);
    assert(msl.find("R0i = as_type<int4>(in.passParameterSem0);") != std::string::npos);
    assert(msl.find("R1i = as_type<int4>(wwhd_gather_ray(in.passParameterSem0, in.passParameterSem1, supportBuffer.tex0Scale));") != std::string::npos);
    assert(msl.find("R2i = as_type<int4>(wwhd_gather_ray(in.passParameterSem0, in.passParameterSem2, supportBuffer.tex0Scale));") != std::string::npos);
    assert(msl.find("R3i = as_type<int4>(in.passParameterSem3);") != std::string::npos);
    assert(msl.find("static float4 wwhd_gather_ray(") < msl.find("fragment FragmentOut main0"));

    std::string glsl = kGlslSrc;
    assert(rewrite(glsl, shadow, false) == 2);
    assert(glsl.find("R1i = floatBitsToInt(wwhdGatherRay(passParameterSem0, passParameterSem1, uf_tex0Scale));") != std::string::npos);
    assert(glsl.find("R2i = floatBitsToInt(wwhdGatherRay(passParameterSem0, passParameterSem2, uf_tex0Scale));") != std::string::npos);
    assert(glsl.find("layout(location = 1) in vec4 passParameterSem1;") != std::string::npos);  // declarations untouched
    assert(glsl.find("vec4 wwhdGatherRay(") < glsl.find("void main("));

    std::string twin = kGlslSrc;
    assert(rewrite(twin, shadow, false, true) == 2);
    assert(twin.find("R1i = floatBitsToInt(wwhdGatherRay(passParameterSem0, passParameterSem1, abs(uf_tex0Scale)));") != std::string::npos);
    assert(twin.find("R2i = floatBitsToInt(wwhdGatherRay(passParameterSem0, passParameterSem2, abs(uf_tex0Scale)));") != std::string::npos);

    // a shader that doesn't read its rays as expected is left alone
    std::string other = "fragment FragmentOut main0(FragmentIn in [[stage_in]]) {\nR0i = as_type<int4>(in.passParameterSem0);\n}\n";
    const std::string before = other;
    assert(rewrite(other, shadow, true) == 0 && other == before);
    // nothing to do for programs without a fix
    std::string none = kMslSrc;
    assert(rewrite(none, Program{}, true) == 0 && none == kMslSrc);
}

// The light buffer's blur (issues #66, #631): both passes take the console-grid taps reading level 0,
// through the overload with the sampler's LOD bias where the shader passes one (Metal always does,
// gfx/sampler_lod_bias.h), on every sample call.
void test_light_buffer_blur() {
    for (uint64_t hash : {0x51a7ccdf69184627ull, 0x16285301a96cbf8dull}) {
        const Program blur = pixel_program_for(448, hash);
        assert(blur.fix == Fix::GuestTapsLevel0 && blur.units == 1u);
        assert(pixel_program_for(656, hash).fix == Fix::None);  // the size is part of the program
    }
    assert(is_guest_taps_size(448) && is_guest_taps_size(656) && !is_guest_taps_size(2112));
    {
        std::vector<uint8_t> zeros(2112, 0);
        assert(guest_taps_program(zeros.data(), 2112).fix == Fix::None);
        assert(guest_taps_program(zeros.data(), 448).fix == Fix::None);
    }
    const Program blur{1u, Fix::GuestTapsLevel0};
    std::string msl = "fragment FragmentOut main0(FragmentIn in [[stage_in]]) {\n"
                      "R1f = (tex0.sample(samplr0, float2(R0f.w,R0f.x)));\nR2f = (tex0.sample(samplr0, float2(R0f.y,R0f.x)));\n}\n";
    assert(rewrite(msl, blur, true) == 2);
    assert(msl.find("wwhd_guest_sample_level0(tex0, samplr0, supportBuffer.tex0Scale, float2(R0f.w,R0f.x))") != std::string::npos);
    assert(msl.find("static float4 wwhd_guest_sample_level0(") < msl.find("fragment FragmentOut main0"));
    assert(msl.find("#define WWHD_FETCH(p) t.sample(s, p, level(0.0))") != std::string::npos);
    std::string biased = "fragment FragmentOut main0(FragmentIn in [[stage_in]]) {\n"
                         "R1f = (tex0.sample(samplr0, float2(R0f.w,R0f.x), bias(supportBuffer.tex0LodBias)));\n}\n";
    assert(rewrite(biased, blur, true) == 1);
    // the bias as a number, as in GLSL: Metal's bias() can't be read back
    assert(biased.find("wwhd_guest_sample_level0(tex0, samplr0, supportBuffer.tex0Scale, float2(R0f.w,R0f.x), "
                       "supportBuffer.tex0LodBias))") != std::string::npos);
    assert(biased.find("bias(supportBuffer.tex0LodBias)") == std::string::npos);
    assert(biased.find("wwhd_guest_sample_level0(texture2d<float> t, sampler s, float2 scale, float2 uv, float lodBias)") <
           biased.find("fragment FragmentOut main0"));
    assert(biased.find("return t.sample(s, uv, bias(lodBias));") != std::string::npos);
    std::string glsl = "void main() {\nR1f = (texture(textureUnitPS0, vec2(R0f.w,R0f.x),uf_tex0LodBias));\n}\n";
    assert(rewrite(glsl, blur, false) == 1);
    assert(glsl.find("wwhdGuestSampleLevel0(textureUnitPS0, uf_tex0Scale, vec2(R0f.w,R0f.x),uf_tex0LodBias)") != std::string::npos);
    assert(glsl.find("vec4 wwhdGuestSampleLevel0(sampler2D t, vec2 scale, vec2 uv, float lodBias)") < glsl.find("void main("));
    assert(glsl.find("#define WWHD_FETCH(p) textureLod(t, p, 0.0)") != std::string::npos);
}

// The bloom extract's taps (issue #307) go through the console-grid helper, on both of its units.
void test_guest_taps_rewritten() {
    const Program extract{3u, Fix::GuestTaps};
    std::string glsl = "void main() {\nR2f = (texture(textureUnitPS0, vec2(R0f.x,R0f.y)));\n"
                       "R4f.x = (texture(textureUnitPS1, vec2(R0f.x,R0f.y)).x);\n}\n";
    assert(rewrite(glsl, extract, false) == 2);
    assert(glsl.find("wwhdGuestSample(textureUnitPS0, uf_tex0Scale, vec2(R0f.x,R0f.y))") != std::string::npos);
    assert(glsl.find("wwhdGuestSample(textureUnitPS1, uf_tex1Scale, vec2(R0f.x,R0f.y))") != std::string::npos);
    assert(glsl.find("vec4 wwhdGuestSample(sampler2D t, vec2 scale, vec2 uv, float lodBias)") < glsl.find("void main("));
    assert(glsl.find("textureGrad(t, p, dx, dy)") != std::string::npos);
    std::string msl = "fragment FragmentOut main0(FragmentIn in [[stage_in]]) {\n"
                      "R2f = (tex0.sample(samplr0, float2(R0f.x,R0f.y)));\n}\n";
    assert(rewrite(msl, extract, true) == 1);
    assert(msl.find("wwhd_guest_sample(tex0, samplr0, supportBuffer.tex0Scale, float2(R0f.x,R0f.y))") != std::string::npos);
    assert(msl.find("static float4 wwhd_guest_sample(") < msl.find("fragment FragmentOut main0"));
    assert(msl.find("gradient2d(dx, dy)") != std::string::npos);
    // with the sampler's LOD bias both backends scale the gradients by 2^bias (gfx/sampler_lod_bias.h)
    std::string biased = "fragment FragmentOut main0(FragmentIn in [[stage_in]]) {\n"
                         "R2f = (tex1.sample(samplr1, float2(R0f.x,R0f.y), bias(supportBuffer.tex1LodBias)));\n}\n";
    assert(rewrite(biased, extract, true) == 1);
    assert(biased.find("wwhd_guest_sample(tex1, samplr1, supportBuffer.tex1Scale, float2(R0f.x,R0f.y), "
                       "supportBuffer.tex1LodBias))") != std::string::npos);
    assert(biased.find("float2 dx = dfdx(uv) * exp2(lodBias), dy = dfdy(uv) * exp2(lodBias);") != std::string::npos);
    assert(glsl.find("vec2 dx = dFdx(uv) * exp2(lodBias), dy = dFdy(uv) * exp2(lodBias);") != std::string::npos);
}

// Console-grid bilinear tap math at whole and fractional scales (including mixed-axis <1x stereo and
// 1x unstretched axis): matches exact continuous integration of the console texels' intervals [i*s, (i+1)*s],
// keeps fetch counts minimal (at most 2 per axis at 0.75x..2x, 3 at 1.501x..3x), and cancels 4-texel
// periodic AO noise to the console's level.
void test_console_grid_fractional() {
    struct Case { int host; int guest; int maxFetches; bool whole; bool mixedAxis; };
    const Case cases[] = {
        {720, 960, 2, false, true},   // 0.75x (HalfSBS 1.5x halved axis, when other axis > 1)
        {960, 960, 1, true, false},   // 1x raw pass-through
        {960, 960, 1, true, true},    // 1x unstretched axis in fractional CDF (stretched 1x aspect)
        {1200, 960, 2, false, false}, // 1.25x
        {1440, 960, 2, false, false}, // 1.5x (1080p)
        {1441, 960, 3, false, false}, // 1.501x (rounded width just above 1.5x)
        {1680, 960, 3, false, false}, // 1.75x (straddles 5 host texels)
        {1920, 960, 2, true, false},  // 2x (1440p)
        {1925, 960, 3, false, false}, // 2.005x (rounded width)
        {2160, 960, 3, false, false}, // 2.25x (75% of 3x dynamic resolution)
        {2400, 960, 3, false, false}, // 2.5x
        {2880, 960, 3, true, false},  // 3x (4K)
        {3840, 960, 4, true, false},  // 4x
    };
    for (const Case& c : cases) {
        const float scale = float(c.host) / float(c.guest);
        std::vector<float> hostTex(c.host);
        for (int j = 0; j < c.host; ++j) hostTex[j] = std::sin(0.37f * float(j)) + 0.5f * std::cos(1.13f * float(j));
        // exact guest texel average over [i*s, (i+1)*s]
        auto guestAvg = [&](int i) {
            const float lo = float(i) * scale, hi = float(i + 1) * scale;
            const int j0 = int(std::floor(lo)), j1 = int(std::ceil(hi));
            float acc = 0.0f;
            for (int j = j0; j < j1; ++j) {
                const float ov = std::fmax(0.0f, std::fmin(float(j + 1), hi) - std::fmax(float(j), lo));
                const int jj = j < 0 ? 0 : (j >= c.host ? c.host - 1 : j);
                acc += ov * hostTex[jj];
            }
            return acc / scale;
        };
        const bool applyRawGuard = !c.mixedAxis;
        for (int k = 10; k < c.guest - 10; k += 17) {
            for (float frac : {0.0f, 0.25f, 0.36f, 0.5f, 0.73f}) {
                const float uv = (float(k) + 0.5f + frac) / float(c.guest);
                const float want = guestAvg(k) * (1.0f - frac) + guestAvg(k + 1) * frac;
                const float tol = c.host == 1925 ? 1e-2f : 1e-4f;
                int fetches = 0;
                const float gotFrac = console_grid_sample_1d(hostTex.data(), c.host, scale, uv, &fetches, 0.0f, true, applyRawGuard);
                assert(std::fabs(gotFrac - want) < tol);
                assert(fetches >= 1 && fetches <= c.maxFetches);
                // whole scales must match both the fractional CDF path (Metal / fallback) and the integer-k whole path
                if (c.whole && !c.mixedAxis) {
                    int wholeFetches = 0;
                    const float gotWhole = console_grid_sample_1d(hostTex.data(), c.host, scale, uv, &wholeFetches, 0.0f, false, true);
                    assert(std::fabs(gotWhole - want) < 1e-4f);
                    assert(wholeFetches >= 1 && wholeFetches <= c.maxFetches);
                }
            }
        }
        // GPU float division (Vulkan 2.5 ULP / Metal fast-math) can nudge sc a few ULPs off exact 1.25/1.5/2.25/2.5 at
        // large texel indices: cnt = ceil(sc + 0.5 - 1e-5) with j0 = floor(a) keeps minimal fetch counts and accuracy
        if (c.host > c.guest && c.host % c.guest != 0 && (c.host * 4) % c.guest == 0) {
            for (int idx : {900, 901}) {
                const float uv = (float(idx) + 0.5f + 0.36f) / float(c.guest);
                const float want = guestAvg(idx) * 0.64f + guestAvg(idx + 1) * 0.36f;
                for (int ulps : {-3, -1, 1, 3}) {
                    float scPerturbed = scale;
                    for (int u = 0; u < (ulps < 0 ? -ulps : ulps); ++u)
                        scPerturbed = std::nextafter(scPerturbed, ulps < 0 ? 0.0f : 1e6f);
                    int fetches = 0;
                    const float got = console_grid_sample_1d(hostTex.data(), c.host, scale, uv, &fetches, scPerturbed, true);
                    assert(fetches >= 1 && fetches <= c.maxFetches);
                    assert(std::fabs(got - want) < 5e-3f);
                }
            }
        }
        // 2.72-guest-texel wave (the #631 frequency): fractional console-grid taps damp it strictly better than a
        // 1-guest-texel area box at every upscaled resolution, including 1.5x (1080p) and 2.25x (dynamic res)
        if (c.host > c.guest) {
            for (int j = 0; j < c.host; ++j)
                hostTex[j] = std::cos(2.0f * float(M_PI) * (float(j) + 0.5f) / (scale * 2.72f));
            auto area1d = [&](float u) {
                const int k = int(std::ceil(scale - 0.001f));
                const float step = scale / (float(c.host) * float(k));
                float s = 0.0f;
                for (int i = 0; i < k; ++i) {
                    const float uu = u + (float(i) + 0.5f - 0.5f * float(k)) * step;
                    const float x = std::fmax(0.0f, std::fmin(float(c.host - 1), uu * float(c.host) - 0.5f));
                    const int idx = int(std::floor(x));
                    const int nxt = idx + 1 < c.host ? idx + 1 : c.host - 1;
                    const float t = x - float(idx);
                    s += hostTex[idx] * (1.0f - t) + hostTex[nxt] * t;
                }
                return s / float(k);
            };
            float gridSq = 0.0f, areaSq = 0.0f;
            for (int j = 20; j < c.host - 20; ++j) {
                const float u = (float(j) + 0.5f) / float(c.host);
                const float du = 1.36f / float(c.guest);
                const float vg = 0.29411766f * console_grid_sample_1d(hostTex.data(), c.host, scale, u) +
                                 0.3529412f * console_grid_sample_1d(hostTex.data(), c.host, scale, u - du) +
                                 0.3529412f * console_grid_sample_1d(hostTex.data(), c.host, scale, u + du);
                const float va = 0.29411766f * area1d(u) + 0.3529412f * area1d(u - du) + 0.3529412f * area1d(u + du);
                gridSq += vg * vg;
                areaSq += va * va;
            }
            assert(gridSq < areaSq);
        }
    }
    // Mixed-axis stereo (0.75x axis when the other axis > 1): guest texel 4 covers [3.0, 3.75], lying
    // entirely in host texel 3 (must not clamp guest width to host width and bleed into host texel 2).
    {
        std::vector<float> halfAxis(720, 0.0f);
        halfAxis[3] = 1.0f;
        int fetches = 0;
        const float got = console_grid_sample_1d(halfAxis.data(), 720, 0.75f, 4.5f / 960.0f, &fetches, 0.0f, true, false);
        assert(std::fabs(got - 1.0f) < 1e-5f && fetches == 2);
    }
    // Boundary overlap impulse (1441 host over 960 guest): guest texel 479 starts at 718.998958...
    // and guest texel 480 ends at 722.001041..., so impulses at host texel 718 and 722 must both
    // contribute (not drop to 0) within float32 ULP at a ~ 719.
    {
        std::vector<float> imp(1441, 0.0f);
        imp[718] = 1.0f;
        int fetches = 0;
        const float gotLeft = console_grid_sample_1d(imp.data(), 1441, 1441.0f / 960.0f, 479.5f / 960.0f, &fetches, 0.0f, true);
        assert(std::fabs(gotLeft - 1.0f / 1441.0f) < 1e-5f && fetches == 3);
        imp[718] = 0.0f;
        imp[722] = 1.0f;
        const float gotRight = console_grid_sample_1d(imp.data(), 1441, 1441.0f / 960.0f, 480.0f / 960.0f, &fetches, 0.0f, true);
        assert(std::fabs(gotRight - 0.5f / 1441.0f) < 1e-5f && fetches == 3);
    }
    // every console-grid helper in both languages early-returns at scale <= 1 and runs the overlap loop above 1
    const Program both{1u, Fix::GuestTaps}, level0{1u, Fix::GuestTapsLevel0};
    for (bool msl : {false, true}) {
        const std::string guard = "    if (scale.x <= 1.001 && scale.y <= 1.001) return ";
        for (const Program& p : {both, level0}) {
            std::string src = msl ? "fragment FragmentOut main0(FragmentIn in [[stage_in]]) {\nR1f = (tex0.sample(samplr0, uv));\n}\n"
                                  : "void main() {\nR1f = (texture(textureUnitPS0, uv));\n}\n";
            assert(rewrite(src, p, msl) == 1);
            int guards = 0;
            for (size_t at = src.find(guard); at != std::string::npos; at = src.find(guard, at + 1)) guards++;
            assert(guards == 4);
        }
    }
    // MSL and GLSL share the single WWHD_GUEST_SAMPLE macro body verbatim for both whole and fractional variants,
    // and clean up their language macro aliases before the shader entry point.
    for (bool fractional : {false, true}) {
        std::string msl = "fragment FragmentOut main0(FragmentIn in [[stage_in]]) {\nR1f = (tex0.sample(samplr0, uv));\n}\n";
        std::string glsl = "void main() {\nR1f = (texture(textureUnitPS0, uv));\n}\n";
        assert(rewrite(msl, both, true, false, fractional) == 1 && rewrite(glsl, both, false, false, fractional) == 1);
        auto extract = [&](const std::string& s) {
            const size_t a = s.find("#define WWHD_GUEST_SAMPLE(FETCH)");
            const size_t b = s.find(fractional ? "return sum / (sc.x * sc.y);" : "return sum / (k.x * k.y);", a);
            assert(a != std::string::npos && b != std::string::npos);
            return s.substr(a, b - a);
        };
        assert(extract(msl) == extract(glsl));
        assert(glsl.find("#undef WWHD_V2") < glsl.find("void main("));
        assert(msl.find("#undef WWHD_V2") < msl.find("fragment FragmentOut main0"));
        if (!fractional) assert(glsl.find("cnt.x <= 2.0") == std::string::npos);
        else assert(glsl.find("cnt.x <= 2.0") != std::string::npos);
    }
    // Shadow-twin edge blur always keeps the general fractional helper even when whole is requested.
    {
        std::string twin =
            "void main()\n{\nR0f = passParameterSem0;\n"
            "R1f = (texture(textureUnitPS0, vec2(R0f.w,R0f.x)));\n"
            "R2f = (texture(textureUnitPS0, vec2(R0f.y,R0f.x)));\n"
            "R0f = (texture(textureUnitPS0, vec2(R0f.z,R0f.x)));\n"
            "passPixelColor0 = vec4(R0f.x, R0f.y, R0f.z, R0f.w);\n}\n";
        assert(rewrite(twin, level0, false, true, false) == 3);
        assert(twin.find("cnt.x <= 2.0") != std::string::npos);
    }
}

// The lit materials' depth-aware upsample of the half-size light buffer: the units they gather from,
// and their grid uniform scaled to the buffer's real size.
void test_gather_grid() {
    assert(gathered_units("R9f = (textureGather(textureUnitPS1, vec2(0.0001) + vec2(R11f.x,R11f.y)).xyzw);\n"
                          "R4f = texture(textureUnitPS2, vec2(R4f.x,R4f.w));\n", false) == 2u);
    assert(gathered_units("R9f = tex1.gather(samplr1, float2(R11f.x,R11f.y));\nR2 = tex12.gather(samplr12, uv);\n", true) ==
           ((1u << 1) | (1u << 12)));
    assert(gathered_units("R9f = (textureGather(textureUnitPS10, uv));\n", false) == 1u << 10);  // not unit 1
    assert(gathered_units("R1f = texture(textureUnitPS0, uv);\n", false) == 0);

    // remapped[0] something else, [1] the grid of a 640x360 buffer (the console's 1280x720 screen)
    float u[8] = {380.0f, 0.005f, 905.0f, 1.0f / 350.0f, 1280.0f, 720.0f, 1.0f / 1280.0f, 1.0f / 720.0f};
    assert(scale_gather_grid(u, 2, 640, 360, 1.0f, 1.0f) == 0 && u[4] == 1280.0f);  // 1x: unchanged
    assert(scale_gather_grid(u, 2, 960, 540, 3.0f, 3.0f) == 0 && u[4] == 1280.0f);  // another buffer's size
    assert(scale_gather_grid(u, 2, 640, 360, 3.0f, 3.0f) == 1);
    assert(u[0] == 380.0f && u[3] == 1.0f / 350.0f);
    assert(u[4] == 3840.0f && u[5] == 2160.0f);
    assert(std::fabs(u[6] * 3840.0f - 1.0f) < 1e-6f && std::fabs(u[7] * 2160.0f - 1.0f) < 1e-6f);
    assert(scale_gather_grid(u, 2, 640, 360, 3.0f, 3.0f) == 0);  // scaled once
    assert(scale_gather_grid(nullptr, 2, 640, 360, 3.0f, 3.0f) == 0);
}

// Depth-aware shadow softening (render::shadow_edges): the mask's twin translation writes a depth key into
// A, and the chain's Gaussian weighs every sample by it when the renderer negates the tex0 scale.
void test_shadow_edges() {
    // the mask's farthest-depth position and its export, as decompiled
    const std::string farthest = "R2i.z = floatBitsToInt(mul_nonIEEE1(intBitsToFloat(backupReg1i), -(intBitsToFloat(uf_remappedPS[0].x))));\n";
    std::string mask = std::string(kGlslSrc);
    mask.insert(mask.rfind("}"), farthest + "passPixelColor0 = vec4(intBitsToFloat(R4i.x), intBitsToFloat(R4i.y), "
                                            "intBitsToFloat(R4i.z), intBitsToFloat(R4i.x));\n");
    // the game's translation: the rays only, the game's mask otherwise (its twins' translation can be keyed)
    std::string game = mask;
    assert(rewrite(game, Program{1u, Fix::GatherRays}, false) == 2);
    assert(game.find("wwhd") != std::string::npos && game.find("wwhdOwnDepth") == std::string::npos &&
           game.find("wwhdShadowKey") == std::string::npos && game.find("uf_tex0Scale.x < 0.0") == std::string::npos);
    assert(shadow_keyable(game) && game.find("wwhdShadowKey") == std::string::npos);
    // the twins' translation: the pixel's own depth for the lookup, and its key in A (B, a shadow term the
    // materials read, is kept), with no test of the scale's sign
    assert(rewrite(mask, Program{1u, Fix::GatherRays}, false, true) == 2);
    assert(mask.find(farthest + "R2i.z = floatBitsToInt(wwhdOwnDepth(textureUnitPS0, "
                                "intBitsToFloat(uf_remappedPS[0].x), intBitsToFloat(uf_remappedPS[0].y)));") != std::string::npos);
    // the key at 16 bits: the fraction of a step in R, the 8-bit steps in A
    assert(mask.find("vec2 wwhdKey = wwhdShadowKey(intBitsToFloat(R2i.z));\npassPixelColor0 = vec4(wwhdKey.x, "
                     "intBitsToFloat(R4i.y), intBitsToFloat(R4i.z), wwhdKey.y);") != std::string::npos);
    assert(mask.find("uf_tex0Scale.x < 0.0") == std::string::npos);
    assert(mask.find("float wwhdOwnDepth(") < mask.find("void main(") && mask.find("vec2 wwhdShadowKey(") < mask.find("void main("));
    assert(mask.find("wwhdOwnNormal(textureUnitPS0") == std::string::npos);  // no normal line: the game's normal
    // the twin is smaller than the scene (kShadowTwinScale): each pixel takes its depth from one scene pixel, by
    // division (exact for 0.75), and its rays move to that pixel's centre in the main body only
    assert(kShadowTwinScale == 0.75f);
    assert(mask.find("ivec2(gl_FragCoord.xy / 0.750000 + 0.001)") != std::string::npos);
    assert(mask.find("vec2 wwhdShift = (floor(gl_FragCoord.xy / 0.750000 + 0.001) + 0.5) * 0.750000 - gl_FragCoord.xy;") >
           mask.find("void main("));
    assert(mask.find("vec4 wwhdSem0 = passParameterSem0 + dFdx(passParameterSem0) * wwhdShift.x + "
                     "dFdy(passParameterSem0) * wwhdShift.y;") != std::string::npos);
    assert(mask.find("in vec4 passParameterSem0;") != std::string::npos);  // declarations untouched
    assert(mask.find("R0i = floatBitsToInt(wwhdSem0);") != std::string::npos);
    // with the normal line: N rebuilt from the pixel's own side of a silhouette
    const std::string normal = "R126i.z = floatBitsToInt(mul_nonIEEE(intBitsToFloat(R126i.z), intBitsToFloat(PS0i)));\n";
    std::string withNormal = std::string(kGlslSrc);
    withNormal.insert(withNormal.rfind("}"), farthest + normal + "passPixelColor0 = vec4(intBitsToFloat(R4i.x), "
                                             "intBitsToFloat(R4i.y), intBitsToFloat(R4i.z), intBitsToFloat(R4i.x));\n");
    assert(rewrite(withNormal, Program{1u, Fix::GatherRays}, false, true) == 2);
    assert(withNormal.find(normal + "{\nvec3 wwhdN = wwhdOwnNormal(textureUnitPS0, ") != std::string::npos);
    assert(withNormal.find("R127i.x = floatBitsToInt(wwhdN.x); R127i.y = floatBitsToInt(wwhdN.y); "
                           "R126i.z = floatBitsToInt(wwhdN.z);") != std::string::npos);
    assert(withNormal.find("vec3 wwhdOwnNormal(") < withNormal.find("void main("));
    assert(withNormal.find("wwhdShadowKey(intBitsToFloat(R2i.z))") != std::string::npos);
    // the export in the NaN guard (finiteColorOutputs): keyed, and the key's export guarded too
    std::string guarded = std::string(kGlslSrc);
    guarded.insert(guarded.rfind("}"), farthest + "passPixelColor0 = wwhd_finite(vec4(intBitsToFloat(R4i.x), "
                                                  "intBitsToFloat(R4i.y), intBitsToFloat(R4i.z), intBitsToFloat(R4i.x)));\n");
    assert(shadow_keyable(guarded) && rewrite(guarded, Program{1u, Fix::GatherRays}, false, true) == 2);
    assert(guarded.find("vec2 wwhdKey = wwhdShadowKey(intBitsToFloat(R2i.z));\npassPixelColor0 = wwhd_finite(vec4(wwhdKey.x, "
                        "intBitsToFloat(R4i.y), intBitsToFloat(R4i.z), wwhdKey.y));") != std::string::npos);
    std::string noExport = kGlslSrc;  // another export: the rays are still fixed, no key
    assert(!shadow_keyable(noExport));
    assert(rewrite(noExport, Program{1u, Fix::GatherRays}, false, true) == 2 && noExport.find("wwhdShadowKey") == std::string::npos);

    // the horizontal Gaussian as decompiled: three taps, the centre first
    const std::string blur =
        "void main()\n{\nR0f = passParameterSem0;\n"
        "R1f.xyzw = (texture(textureUnitPS0, vec2(R0f.w,R0f.x)).xyzw);\n"
        "R2f.xyzw = (texture(textureUnitPS0, vec2(R0f.y,R0f.x)).xyzw);\n"
        "R0f.xyzw = (texture(textureUnitPS0, vec2(R0f.z,R0f.x)).xyzw);\n"
        "R0f.x = R0f.x * intBitsToFloat(0x3eb4b4b5) + R123f.w;\n"
        "passPixelColor0 = vec4(R0f.x, R0f.y, R0f.z, R0f.w);\n}\n";
    // the game's own translation: the console-grid taps alone, as before the option (Original runs none of the twin code)
    std::string gameBlur = blur, plain = blur;
    assert(rewrite(gameBlur, Program{1u, Fix::GuestTapsLevel0}, false) == 3 && rewrite_area_taps(plain, 1u, false, true) == 3);
    assert(gameBlur == plain && gameBlur.find("wwhdEdge") == std::string::npos &&
           gameBlur.find("uf_tex0Scale.x < 0.0") == std::string::npos);
    // the twins' translation
    std::string glsl = blur;
    assert(rewrite(glsl, Program{1u, Fix::GuestTapsLevel0}, false, true) == 3);
    for (const char* tap : {"wwhdEdgeTap(textureUnitPS0, uf_tex0Scale, 0, vec2(R0f.w,R0f.x))",
                            "wwhdEdgeTap(textureUnitPS0, uf_tex0Scale, 1, vec2(R0f.y,R0f.x))",
                            "wwhdEdgeTap(textureUnitPS0, uf_tex0Scale, 2, vec2(R0f.z,R0f.x))"})
        assert(glsl.find(tap) != std::string::npos);
    // without the decompiler's padding (another uniform layout): no hybrid weight, both ways
    assert(glsl.find("passPixelColor0 = uf_tex0Scale.x < 0.0 ? wwhdEdgeBlur(textureUnitPS0, abs(uf_tex0Scale), 0.0) : "
                     "vec4(R0f.x, R0f.y, R0f.z, R0f.w);") != std::string::npos);
    assert(glsl.find("return wwhdGuestSampleLevel0(t, abs(scale), uv);") != std::string::npos);  // positive: as before
    // negated: the game's tap is not read, only its position kept for the edge blur
    assert(glsl.find("wwhdTapUv[i] = uv;\n    if (scale.x < 0.0) return vec4(0.0);\n    return wwhdGuestSampleLevel0(") !=
           std::string::npos);
    assert(glsl.find("vec4 wwhdGuestSampleLevel0(sampler2D t") < glsl.find("vec4 wwhdEdgeTap("));
    assert(glsl.find("vec4 wwhdEdgeBlur(") < glsl.find("void main("));
    assert(glsl.find("min(abs(plain), abs(cont))") != std::string::npos && glsl.find("r.xw = own.xw;") != std::string::npos);
    assert(glsl.find("return v.w + v.x / 255.0;") != std::string::npos);  // the key at 16 bits
    // the key is compared with the pixel's surface continued (its slope), on whole texels
    assert(glsl.find("float wwhdKeySlope(") < glsl.find("vec4 wwhdEdgeBlur(") &&
           glsl.find("dot(slope, vec2(q - ivec2(gl_FragCoord.xy)))") != std::string::npos);
    assert(glsl.find("vec4 v = texture(t, ") == std::string::npos);
    // a texel behind the pixel's surface keeps at least the hybrid weight (one-sided)
    assert(glsl.find("plain > 0.0 && cont > 0.0 ? max(keep, rims) : keep") != std::string::npos);
    assert(rims_offset(glsl, 16) == -1);  // nothing to write
    // with the padding, the weight comes from the decompiler's padding before uf_tex0Scale
    const std::string block = "layout(set = 1, binding = 1) uniform ufBlock\n{\nuniform vec4 uf_fragCoordScaleCompatPadding;\n"
                              "uniform vec2 uf_tex0Scale;\n};\n";
    {
        std::string padded = block + blur;
        assert(rewrite(padded, Program{1u, Fix::GuestTapsLevel0}, false, true) == 3);
        assert(padded.find("passPixelColor0 = uf_tex0Scale.x < 0.0 ? wwhdEdgeBlur(textureUnitPS0, abs(uf_tex0Scale), "
                           "clamp(uf_fragCoordScaleCompatPadding.x, 0.0, 1.0)) : vec4(R0f.x, R0f.y, R0f.z, R0f.w);") !=
               std::string::npos);
        assert(rims_offset(padded, 16) == 0 && rims_offset(padded, 48) == 32 && rims_offset(padded, 8) == -1);
    }
    // the export in the NaN guard (finiteColorOutputs): the edge blur's export guarded too
    {
        std::string guarded = blur;
        const std::string out = "passPixelColor0 = vec4(R0f.x, R0f.y, R0f.z, R0f.w);";
        guarded.replace(guarded.find(out), out.size(), "passPixelColor0 = wwhd_finite(vec4(R0f.x, R0f.y, R0f.z, R0f.w));");
        assert(rewrite(guarded, Program{1u, Fix::GuestTapsLevel0}, false, true) == 3);
        assert(guarded.find("passPixelColor0 = wwhd_finite(uf_tex0Scale.x < 0.0 ? wwhdEdgeBlur(textureUnitPS0, "
                            "abs(uf_tex0Scale), 0.0) : vec4(R0f.x, R0f.y, R0f.z, R0f.w));") != std::string::npos);
    }
    // taps that add the sampler's LOD bias (gfx/sampler_lod_bias.h, MoltenVK) go through the overload taking it
    {
        std::string biased = blur;
        const std::string bias = ",uf_tex0LodBias)";
        for (size_t at = biased.find(").xyzw);"); at != std::string::npos; at = biased.find(").xyzw);", at + bias.size()))
            biased.replace(at, 1, bias);
        assert(rewrite(biased, Program{1u, Fix::GuestTapsLevel0}, false, true) == 3);
        assert(biased.find("wwhdEdgeTap(textureUnitPS0, uf_tex0Scale, 0, vec2(R0f.w,R0f.x),uf_tex0LodBias)") !=
               std::string::npos);
        assert(biased.find("vec4 wwhdEdgeTap(sampler2D t, vec2 scale, int i, vec2 uv, float lodBias)") <
               biased.find("void main("));
        assert(biased.find("return wwhdGuestSampleLevel0(t, abs(scale), uv, lodBias);") != std::string::npos);
    }
    // Metal keeps the console-grid taps only
    std::string msl = "fragment FragmentOut main0(FragmentIn in [[stage_in]]) {\n"
                      "R1f = (tex0.sample(samplr0, float2(R0f.w,R0f.x)));\n}\n";
    assert(rewrite(msl, Program{1u, Fix::GuestTapsLevel0}, true) == 1 && msl.find("wwhd_guest_sample_level0(tex0") != std::string::npos);
    // a different blur body is left with the console-grid taps
    std::string two = "void main() {\nR1f = (texture(textureUnitPS0, vec2(R0f.w,R0f.x)));\n"
                      "passPixelColor0 = vec4(R0f.x, R0f.y, R0f.z, R0f.w);\n}\n";
    assert(rewrite(two, Program{1u, Fix::GuestTapsLevel0}, false, true) == 1 && two.find("wwhdEdge") == std::string::npos);
    assert(two.find("passPixelColor0 = vec4(R0f.x, R0f.y, R0f.z, R0f.w);") != std::string::npos);
}

void test_classification() {
    unsigned char zeros[2112] = {};
    assert(pixel_program(zeros, sizeof zeros).fix == Fix::None);
    assert(pixel_program(zeros, 448).fix == Fix::None);
    assert(pixel_program(zeros, 656).fix == Fix::None);  // the bloom extract's size, another program
    assert(pixel_program_for(656, 0x3a8d0f3808f1501bull).fix == Fix::GuestTaps);  // the bloom extract
    assert(pixel_program_for(2112, 0x62ae9ab4cb625546ull).fix == Fix::GatherRays);  // the sun shadow mask
    assert(pixel_program(nullptr, 2112).units == 0);
    // pixel_program hashes the sizes of the same table pixel_program_for reads
    for (const KnownProgram& known : kPrograms) {
        assert(pixel_program_for(known.size, known.hash).fix == known.program.fix);
        assert(pixel_program_for(known.size + 4, known.hash).fix == Fix::None);
    }
    assert(gfx::program_kind(zeros, 560, false) == gfx::ProgramKind::Other);  // the point-light passes' sizes
    assert(gfx::program_kind(zeros, 688, false) == gfx::ProgramKind::Other);
    assert(gfx::program_kind(zeros, 656, false) == gfx::ProgramKind::Other);  // the bloom chain's sizes
    assert(gfx::program_kind(zeros, 768, false) == gfx::ProgramKind::Other);
    assert(gfx::program_kind(zeros, 416, false) == gfx::ProgramKind::Other);  // the chain's helpers' size
    assert(gfx::program_kind(zeros, 448, false) == gfx::ProgramKind::Other);  // the softening chain's sizes
    assert(gfx::program_kind(zeros, 160, false) == gfx::ProgramKind::Other);
    assert(gfx::program_kind(nullptr, 768, false) == gfx::ProgramKind::Other);
    assert(gfx::size_request(gfx::ProgramKind::BloomHelper).claim == gfx::TargetSize::Internal);  // never claims
    assert(gfx::size_request(gfx::ProgramKind::DepthDownsample).claim == gfx::TargetSize::Internal);
    assert(gfx::size_request(gfx::ProgramKind::DepthDownsample).renews == gfx::TargetSize::Light);
    assert(gfx::size_request(gfx::ProgramKind::PointLight).claim == gfx::TargetSize::Light);
}
}  // namespace

int main() {
    test_gather_ray_math();
    test_rewrite_gather_rays();
    test_light_buffer_blur();
    test_guest_taps_rewritten();
    test_console_grid_fractional();
    test_gather_grid();
    test_shadow_edges();
    test_classification();
    std::puts("area_sample: ok");
    return 0;
}
