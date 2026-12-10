// SMAA shader sources and textures for both renderers (smaa.h).
#include "smaa.h"

#include <cstdio>
#include <cctype>
#include <string>

#include "../../third_party/smaa/AreaTex.h"
#include "../../third_party/smaa/SearchTex.h"

namespace smaa {
namespace {
// SMAA.hlsl (tools/smaa_embed.py)
const std::string& reference() {
    static const std::string text =
#include "../../third_party/smaa/smaa_source.inc"
        ;
    return text;
}
// every `from` in s replaced by `to` where it starts a word (the character before it is no letter, digit or _)
std::string replace_words(std::string s, const std::string& from, const std::string& to) {
    for (size_t at = s.find(from); at != std::string::npos; at = s.find(from, at)) {
        const char before = at ? s[at - 1] : ' ';
        if (std::isalnum(static_cast<unsigned char>(before)) || before == '_') {
            at += from.size();
            continue;
        }
        s.replace(at, from.size(), to);
        at += to.size();
    }
    return s;
}
// the edge detection's `discard` (pixels without an edge): return no edge, so the target needs no clear
std::string without_discard(const std::string& s) { return replace_words(s, "discard;", "return float2(0.0, 0.0);"); }
}  // namespace

const unsigned char* area_texture() {
    static_assert(AREATEX_WIDTH == kAreaWidth && AREATEX_HEIGHT == kAreaHeight && AREATEX_PITCH == kAreaWidth * 2, "area texture");
    return areaTexBytes;
}
const unsigned char* search_texture() {
    static_assert(SEARCHTEX_WIDTH == kSearchWidth && SEARCHTEX_HEIGHT == kSearchHeight, "search texture");
    return searchTexBytes;
}

const char* glsl(Pass pass) {
    static std::string sources[3];
    std::string& s = sources[pass];
    if (!s.empty()) return s.c_str();
    s = "#version 450\n"
        "layout(push_constant) uniform PushBlock { vec4 r0, r1, r2, t, z, rect, a; } pc;\n"
        "#define SMAA_RT_METRICS pc.a\n"
        "#define SMAA_GLSL_4 1\n"
        "#define SMAA_PRESET_HIGH 1\n"
        "#define SMAA_INCLUDE_VS 1\n"
        "#define SMAA_INCLUDE_PS 1\n";
    s += without_discard(reference());
    s += "\nlayout(location=0) in vec2 uv;\nlayout(location=0) out vec4 result;\n";
    switch (pass) {
    case kEdges:
        s += "layout(set=0,binding=0) uniform sampler2D colorTex;\n"
             "void main() {\n"
             "  vec4 offset[3]; SMAAEdgeDetectionVS(uv, offset);\n"
             "  result = vec4(SMAAColorEdgeDetectionPS(uv, offset, colorTex), 0.0, 0.0);\n"
             "}\n";
        break;
    case kWeights:
        s += "layout(set=0,binding=0) uniform sampler2D edgesTex;\n"
             "layout(set=0,binding=1) uniform sampler2D areaTex;\n"
             "layout(set=0,binding=2) uniform sampler2D searchTex;\n"
             "void main() {\n"
             "  vec2 pixcoord; vec4 offset[3]; SMAABlendingWeightCalculationVS(uv, pixcoord, offset);\n"
             "  result = SMAABlendingWeightCalculationPS(uv, pixcoord, offset, edgesTex, areaTex, searchTex, vec4(0.0));\n"
             "}\n";
        break;
    case kBlend:
        s += "layout(set=0,binding=0) uniform sampler2D colorTex;\n"
             "layout(set=0,binding=1) uniform sampler2D blendTex;\n"
             "void main() {\n"
             "  vec4 offset; SMAANeighborhoodBlendingVS(uv, offset);\n"
             "  result = vec4(SMAANeighborhoodBlendingPS(uv, offset, colorTex, blendTex).rgb, textureLod(colorTex, uv, 0.0).a);\n"
             "}\n";
        break;
    }
    return s.c_str();
}

std::string msl_source(uint32_t w, uint32_t h) {
    // MSL has no array or out parameters: SMAA's `float4 offset[3]` and `out`/`inout` parameters become
    // thread pointers and references (their uses read the same); and SMAAMovc below
    // (plain text replacements: no std::regex, whose recursion can run out of a thread's stack on 55 KB of text)
    std::string body = without_discard(reference());
    body = replace_words(body, "out float4 offset[3]", "thread float4* offset");
    body = replace_words(body, "float4 offset[3]", "thread float4* offset");
    for (const char* type : {"float2", "float4", "bool2", "bool4"}) {
        body = replace_words(body, std::string("inout ") + type + " ", std::string("thread ") + type + "& ");
        body = replace_words(body, std::string("out ") + type + " ", std::string("thread ") + type + "& ");
    }
    // (a reference cannot bind to a swizzle: the corner patterns work on a copy of the two weights, SMAAMovc's
    // four-component form moves each component itself)
    for (const char* sw : {"rg", "ba"}) {
        const std::string w = std::string("weights.") + sw;
        for (const char* call : {"SMAADetectHorizontalCornerPattern(SMAATexturePass2D(edgesTex), ",
                                 "SMAADetectVerticalCornerPattern(SMAATexturePass2D(edgesTex), "}) {
            const std::string from = call + w + ", ";
            for (size_t at = body.find(from); at != std::string::npos; at = body.find(from, at)) {
                const size_t end = body.find(';', at);
                const std::string rest = body.substr(at + from.size(), end - at - from.size());
                const std::string to = "{ float2 smaaW = " + w + "; " + call + "smaaW, " + rest + "; " + w + " = smaaW; }";
                body.replace(at, end + 1 - at, to);
                at += to.size();
            }
        }
    }
    for (const char* sw : {"xy", "zw"}) {
        const std::string c = sw;
        body = replace_words(body, "SMAAMovc(cond." + c + ", variable." + c + ", value." + c + ");",
                             "SMAA_FLATTEN if (cond." + c + ".x) variable." + c + ".x = value." + c + ".x; SMAA_FLATTEN if (cond." + c +
                                 ".y) variable." + c + ".y = value." + c + ".y;");
    }
    char metrics[160];
    std::snprintf(metrics, sizeof metrics, "#define SMAA_RT_METRICS float4(1.0 / %u.0, 1.0 / %u.0, %u.0, %u.0)\n", w, h, w, h);
    std::string s = "#include <metal_stdlib>\nusing namespace metal;\n";
    s += metrics;
    s += "#define SMAA_CUSTOM_SL 1\n"
         "#define SMAA_PRESET_HIGH 1\n"
         "#define SMAA_INCLUDE_VS 1\n"
         "#define SMAA_INCLUDE_PS 1\n"
         "constexpr sampler LinearSampler(filter::linear, address::clamp_to_edge);\n"
         "constexpr sampler PointSampler(filter::nearest, address::clamp_to_edge);\n"
         "#define SMAATexture2D(tex) texture2d<float> tex\n"
         "#define SMAATexturePass2D(tex) tex\n"
         "#define SMAASampleLevelZero(tex, coord) tex.sample(LinearSampler, coord, level(0))\n"
         "#define SMAASampleLevelZeroPoint(tex, coord) tex.sample(PointSampler, coord, level(0))\n"
         "#define SMAASampleLevelZeroOffset(tex, coord, off) tex.sample(LinearSampler, coord, level(0), off)\n"
         "#define SMAASample(tex, coord) tex.sample(LinearSampler, coord)\n"
         "#define SMAASamplePoint(tex, coord) tex.sample(PointSampler, coord)\n"
         "#define SMAASampleOffset(tex, coord, off) tex.sample(LinearSampler, coord, off)\n"
         "#define SMAA_FLATTEN\n"
         "#define SMAA_BRANCH\n"
         "#define lerp(a, b, t) mix(a, b, t)\n"
         "#define mad(a, b, c) fma(a, b, c)\n";
    s += body;
    s += "\nstruct SmaaOut { float4 pos [[position]]; float2 uv; };\n"
         "vertex SmaaOut smaa_vs(uint vid [[vertex_id]]) {\n"
         "  float2 p = float2((vid << 1) & 2, vid & 2);\n"
         "  SmaaOut o; o.uv = p; o.pos = float4(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0, 0.0, 1.0); return o;\n"
         "}\n"
         "fragment float4 smaa_edges_fs(SmaaOut in [[stage_in]], texture2d<float> colorTex [[texture(0)]]) {\n"
         "  float4 offset[3]; SMAAEdgeDetectionVS(in.uv, offset);\n"
         "  return float4(SMAAColorEdgeDetectionPS(in.uv, offset, colorTex), 0.0, 0.0);\n"
         "}\n"
         "fragment float4 smaa_weights_fs(SmaaOut in [[stage_in]], texture2d<float> edgesTex [[texture(0)]],\n"
         "                                texture2d<float> areaTex [[texture(1)]], texture2d<float> searchTex [[texture(2)]]) {\n"
         "  float2 pixcoord; float4 offset[3]; SMAABlendingWeightCalculationVS(in.uv, pixcoord, offset);\n"
         "  return SMAABlendingWeightCalculationPS(in.uv, pixcoord, offset, edgesTex, areaTex, searchTex, float4(0.0));\n"
         "}\n"
         "fragment float4 smaa_blend_fs(SmaaOut in [[stage_in]], texture2d<float> colorTex [[texture(0)]],\n"
         "                              texture2d<float> blendTex [[texture(1)]]) {\n"
         "  float4 offset; SMAANeighborhoodBlendingVS(in.uv, offset);\n"
         "  return float4(SMAANeighborhoodBlendingPS(in.uv, offset, colorTex, blendTex).rgb,\n"
         "                colorTex.sample(LinearSampler, in.uv, level(0)).a);\n"
         "}\n";
    return s;
}
}  // namespace smaa
