// Button art drawn by the port itself. Shoulder lettering is sampled at run time from the game's
// HUD font (button_glyph_font.cpp); the frame and the PlayStation shapes below are plain geometry
// (a rounded box, a disc, two strokes, a ring, a square, a triangle): no image files, fonts or
// third-party artwork are shipped or copied.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <vector>

namespace button_glyphs {

// Original button frame only. Lettering is sampled at run time from the game's HUD font.
constexpr uint32_t shoulder_background(int x, int y) {
    if (x < 2 || x > 61 || y < 10 || y > 53) return 0;
    const int cx = x < 8 ? 8 : x > 55 ? 55 : x;
    const int cy = y < 16 ? 16 : y > 47 ? 47 : y;
    const int distance = (x-cx)*(x-cx) + (y-cy)*(y-cy);
    if (distance > 36) return 0;
    const uint32_t shade = distance > 16 || x < 4 || x > 59 || y < 12 || y > 51 ? 112 : 218 + (53-y)/3;
    return (shade << 24) | (shade << 16) | (shade << 8) | 255;
}

// PlayStation-style face shapes for the Wii U A, B, X, Y (by label: Cross is A, Circle B,
// Square X, Triangle Y). Colours follow the common PlayStation convention. Without colours the
// dialog icon's shape is dark grey on its disc, and the HUD's bare shape is white coverage: the
// game draws it with its own letter colours (button_glyphs.cpp, coverage_sheet).
constexpr uint32_t kShapeColours[4] = {0x3C7DD9FF, 0xD9413CFF, 0xD05FB0FF, 0x2AA67DFF};
constexpr uint32_t kShapeInk = 0x3A3A3AFF;
// The GameCube look, in the colours of the GameCube release's HUD: a teal A, red-orange B, pale
// lavender X and Y beans on dark discs, a purple Z bar and bluish grey L/R plates.
constexpr uint32_t kGameCubeA = 0x30BA9EFF, kGameCubeB = 0xE45247FF, kGameCubeItem = 0xC1AFCEFF;
constexpr uint32_t kGameCubeZ = 0x912ED0FF, kGameCubeShoulder = 0x7F8491FF, kGameCubeStar = 0xA3FFDBFF;
// The cluster's A: its glyph is this much larger than the A picture, a ring around a disc 1.3
// times the plain A's; that disc (to the outside of its light rim) is kGameCubeADisc of the
// picture's size in radius (22.2 of the ring cell's 64).
constexpr float kGameCubeRingScale = 1.588f, kGameCubeADisc = 1.588f * 22.2f / 64.f;
// The parry A's star reaches past that ring: its picture is this much larger again.
constexpr float kGameCubeStarScale = 1.2f;
// The cluster's R plate: this much larger than its pane, for the GameCube HUD's size next to A.
constexpr float kGameCubeRPlateScale = 1.16f;

namespace art {
inline float segment(float px, float py, float ax, float ay, float bx, float by) {
    const float dx = bx-ax, dy = by-ay;
    const float t = std::clamp(((px-ax)*dx + (py-ay)*dy) / (dx*dx + dy*dy), 0.0f, 1.0f);
    return std::hypot(px - (ax + t*dx), py - (ay + t*dy));
}
// Distance from (x, y) (relative to the shape's centre, y down) to the outline of shape `face`
// with half-size s.
inline float shape_distance(int face, float x, float y, float s) {
    switch (face) {
    case 0: return std::min(segment(x, y, -s, -s, s, s), segment(x, y, -s, s, s, -s));  // cross
    case 1: return std::fabs(std::hypot(x, y) - s);                                   // circle
    case 2: return std::fabs(std::max(std::fabs(x), std::fabs(y)) - s*0.9f);          // square
    default: {                                                                        // triangle
        const float top = -s*1.0f, base = s*0.68f, half = s*1.02f;
        return std::min({segment(x, y, 0, top, -half, base), segment(x, y, -half, base, half, base),
                         segment(x, y, half, base, 0, top)});
    }
    }
}
}  // namespace art

// One 64x64 cell, RGBA (0xRRGGBBAA), top-down. `disc`: the dialog icon, a light disc with a rim
// sized like the game's icon font glyphs (centre 32,29, radius 21); otherwise the bare shape for
// the HUD letter panes, which sit on the game's own button pictures.
constexpr float kDiscStroke = 4.2f, kBareStroke = 8.0f;  // stroke widths in cell pixels
inline uint32_t face_shape(int face, bool colour, bool disc, int x, int y) {
    const float cx = 32, cy = disc ? 29 : 32, s = disc ? 10.5f : 21.0f, width = disc ? kDiscStroke : kBareStroke;
    const uint32_t ink = colour ? kShapeColours[face & 3] : disc ? kShapeInk : 0xFFFFFFFFu;
    float r = 0, g = 0, b = 0, a = 0;
    constexpr int kSamples = 4;  // 4x4 supersampling for smooth edges
    for (int sy = 0; sy < kSamples; sy++) for (int sx = 0; sx < kSamples; sx++) {
        const float px = x + (sx + 0.5f)/kSamples - cx, py = y + (sy + 0.5f)/kSamples - cy;
        uint32_t c = 0;
        if (art::shape_distance(face, px, py, s) <= width*0.5f) c = ink;
        else if (disc) {
            const float d = std::hypot(px, py);
            if (d <= 19.2f) c = 0xF2F2F2FF;
            else if (d <= 21.0f) c = 0xA8A8A8FF;
        }
        if (!c) continue;
        r += (c >> 24) & 255; g += (c >> 16) & 255; b += (c >> 8) & 255; a += 1;
    }
    if (a == 0) return 0;
    const auto channel = [&](float v) { return (uint32_t)std::lround(v / a); };  // straight colour
    const uint32_t alpha = (uint32_t)std::lround(255.0f * a / (kSamples*kSamples));
    return channel(r) << 24 | channel(g) << 16 | channel(b) << 8 | alpha;
}

namespace art {
// Supersampling of `at(px, py)`, a straight RGBA colour at a point relative to the cell's centre
// (y down), over the pixel whose top-left corner is (x, y) and whose side is `pixel`, in the cell's
// 64-unit coordinates, into one straight-alpha pixel: 4x4 samples a 64-unit pixel, 2x2 a pixel of
// half that or less (the same spacing).
template <class At> uint32_t supersample(float x, float y, float pixel, At&& at) {
    const int n = pixel <= 0.5f ? 2 : 4;
    float r = 0, g = 0, b = 0, a = 0;
    for (int sy = 0; sy < n; ++sy) for (int sx = 0; sx < n; ++sx) {
        const uint32_t c = at(x + (sx + .5f) / n * pixel - 32.f, y + (sy + .5f) / n * pixel - 32.f);
        const float alpha = (c & 255) / 255.f;
        r += ((c >> 24) & 255) * alpha; g += ((c >> 16) & 255) * alpha; b += ((c >> 8) & 255) * alpha; a += alpha;
    }
    if (a <= 0) return 0;
    const auto ch = [&](float v) { return (uint32_t)std::lround(v / a); };
    return ch(r) << 24 | ch(g) << 16 | ch(b) << 8 | (uint32_t)std::lround(255 * a / (n * n));
}
// Signed distance to a rounded box centred on the origin.
inline float rounded_box(float x, float y, float halfw, float halfh, float radius) {
    const float qx = std::fabs(x) - (halfw - radius), qy = std::fabs(y) - (halfh - radius);
    return std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - radius;
}
// A smooth closed outline: a closed uniform cubic B-spline over its control points, flattened
// into a polygon of `per_span` points per span.
inline std::vector<std::array<float, 2>> outline(const float (*ctrl)[2], int n, int per_span = 16) {
    std::vector<std::array<float, 2>> poly;
    for (int j = 0; j < n; ++j) for (int s = 0; s < per_span; ++s) {
        const float u = float(s) / per_span;
        const float w[4] = {(1-u)*(1-u)*(1-u)/6, (3*u*u*u - 6*u*u + 4)/6, (-3*u*u*u + 3*u*u + 3*u + 1)/6, u*u*u/6};
        float x = 0, y = 0;
        for (int k = 0; k < 4; ++k) { const float* c = ctrl[(j - 1 + k + n) % n]; x += w[k]*c[0]; y += w[k]*c[1]; }
        poly.push_back({x, y});
    }
    return poly;
}
// Signed distance to a closed polygon: negative inside (squared per edge, one root at the end).
inline float outline_distance(const std::vector<std::array<float, 2>>& poly, float x, float y) {
    float best = 1e18f;
    bool inside = false;
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const auto& p = poly[i]; const auto& q = poly[j];
        const float dx = q[0] - p[0], dy = q[1] - p[1];
        const float t = std::clamp(((x - p[0]) * dx + (y - p[1]) * dy) / (dx * dx + dy * dy), 0.f, 1.f);
        const float ex = x - (p[0] + t * dx), ey = y - (p[1] + t * dy);
        best = std::min(best, ex * ex + ey * ey);
        if ((p[1] > y) != (q[1] > y) && x < dx * (y - p[1]) / dy + p[0]) inside = !inside;
    }
    return inside ? -std::sqrt(best) : std::sqrt(best);
}
// The furthest a polygon reaches from the origin.
inline float outline_reach(const std::vector<std::array<float, 2>>& poly) {
    float reach = 0;
    for (const auto& p : poly) reach = std::max(reach, std::hypot(p[0], p[1]));
    return reach;
}
// `ink` laid over `base` with coverage c (0..1): straight RGBA.
inline uint32_t over(uint32_t base, uint32_t ink, float c) {
    if (c <= 0) return base;
    c = std::min(c, 1.f);
    const float ba = (base & 255) / 255.f, a = ba * (1 - c) + c;
    uint32_t out = (uint32_t)std::lround(a * 255);
    for (int shift = 24; shift > 0; shift -= 8) {
        const float v = (((base >> shift) & 255) * ba * (1 - c) + ((ink >> shift) & 255) * c) / a;
        out |= (uint32_t)std::lround(v) << shift;
    }
    return out;
}
}  // namespace art

// A letter's coverage (0..1) at (u, v), in units of its cap height from the letter's centre, y
// down. The atlas samples the game's own HUD font (button_glyph_font.cpp); without it, simple
// stroke letters stand in (stroke_letter).
using LetterShape = std::function<float(float, float)>;
inline LetterShape stroke_letter(char letter) {
    return [letter](float u, float v) {
        const float x = u * 20.f, y = v * 20.f;
        auto hits = [&](std::initializer_list<std::array<float, 4>> lines) {
            for (const auto& l : lines) if (art::segment(x, y, l[0], l[1], l[2], l[3]) < 2.f) return 1.f;
            return 0.f;
        };
        switch (letter) {
        case 'A': return hits({{-8,10,0,-10},{0,-10,8,10},{-5,3,5,3}});
        case 'B': return hits({{-5,-10,-5,10},{-5,-10,3,-10},{3,-10,7,-6},{7,-6,7,-2},{7,-2,2,0},
                               {2,0,7,3},{7,3,7,7},{7,7,3,10},{3,10,-5,10}});
        case 'X': return hits({{-6,-10,6,10},{6,-10,-6,10}});
        case 'Y': return hits({{-7,-10,0,0},{7,-10,0,0},{0,0,0,10}});
        case 'Z': return hits({{-7,-10,7,-10},{7,-10,-7,10},{-7,10,7,10}});
        case 'L': return hits({{-6,-10,-6,10},{-6,10,7,10}});
        case 'S': return hits({{6,-8,3,-10},{3,-10,-3,-10},{-3,-10,-6,-7},{-6,-7,-6,-3},{-6,-3,-3,0},{-3,0,3,0},
                               {3,0,6,3},{6,3,6,7},{6,7,3,10},{3,10,-3,10},{-3,10,-6,8}});
        case ' ': return 0.f;
        default:  return hits({{-6,-10,3,-10},{-6,-10,-6,10},{3,-10,6,-7},{6,-7,6,-3},{6,-3,3,0},{3,0,-6,0},{0,0,6,10}});
        }
    };
}

// The GameCube HUD's proportions: B-spline outlines fitted to the middle of the edges in
// screenshots of it (the beans' outer sides and the R plate lightly smoothed), for the X and Y
// beans (in their dark disc's radii, from the disc's centre) and the R plate (in its half-size,
// from its centre). Fresh geometry: a few control points each, no artwork.
constexpr float kGameCubeBeanX[8][2] = {{-0.0334f,-1.0537f},{0.6321f,-0.8014f},{0.9738f,-0.2988f},{0.9574f,0.3402f},
                                        {0.6235f,0.8070f},{0.0096f,0.7498f},{0.1770f,-0.1017f},{-0.4632f,-0.5299f}};
constexpr float kGameCubeBeanY[10][2] = {{0.0030f,-0.9649f},{0.4978f,-0.8532f},{0.8054f,-0.5483f},{0.7204f,-0.0515f},
                                         {-0.0787f,-0.0979f},{-0.2024f,0.2526f},{-0.7439f,0.4771f},{-0.9634f,-0.0333f},
                                         {-0.8207f,-0.4778f},{-0.4719f,-0.8260f}};
// The R plate's four corners are doubled control points (where its straight left and bottom edges
// meet the curves), so they turn sharply as on the GameCube.
constexpr float kGameCubeRPlate[13][2] = {{0.8410f,0.8641f},{0.8410f,0.8641f},{0.0389f,0.9935f},{0.0389f,0.9935f},
                                          {-0.3690f,0.4889f},{-0.9225f,0.3345f},{-0.9225f,0.3345f},{-1.0969f,-0.4880f},
                                          {-1.0969f,-0.4880f},{-0.4902f,-0.7923f},{0.2890f,-0.9322f},{0.8113f,-0.5535f},
                                          {0.9219f,0.2384f}};

// Original controller inspired buttons in the GameCube HUD's proportions: a large A, a smaller B,
// and X and Y as a dark see-through disc carrying a bean on its outer side, with the letter on the
// side toward A. A and B have a light rim and a thin grey edge; `framed` adds a faint dark edge.
// `ring`: the HUD cluster's A, a smaller disc inside a see-through ring (kGameCubeRingScale). The
// face letters lean like the GameCube's italic lettering. (x, y) is a pixel's top-left corner in
// the cell's 64-unit coordinates, `pixel` its side. `solid`: X and Y's disc opaque, for pale backgrounds.
inline uint32_t gamecube_icon(int face, bool framed, float x, float y, bool letter = true, bool ring = false,
                              const LetterShape* glyph = nullptr, float pixel = 1.f, bool solid = false) {
    ring = ring && face == 0;
    static const LetterShape strokes[4] = {stroke_letter('A'), stroke_letter('B'), stroke_letter('X'), stroke_letter('Y')};
    const LetterShape& shape = glyph ? *glyph : strokes[face & 3];
    constexpr float kSlant = 0.2f;
    if (face >= 2) {
        // The bean in units of 27.6, on a dark disc a little smaller (26.5), with a white border of 2.9
        constexpr float kDisc = 27.6f, kTint = 26.5f;
        static const auto bean_x = art::outline(kGameCubeBeanX, 8), bean_y = art::outline(kGameCubeBeanY, 10);
        static const float reach_x = art::outline_reach(bean_x) * kDisc, reach_y = art::outline_reach(bean_y) * kDisc;
        const auto& bean_outline = face == 2 ? bean_x : bean_y;
        const float reach = face == 2 ? reach_x : reach_y;
        const float letter_x = face == 2 ? -10.65f : 5.95f, letter_y = face == 2 ? 4.1f : 11.75f;
        const float height = face == 2 ? 16.0f : 16.25f;
        return art::supersample(x, y, pixel, [&](float px, float py) -> uint32_t {
            const float d = std::hypot(px, py);
            // beyond the bean's reach only "outside" matters: skip the outline
            const float bean = d > reach ? d - reach : art::outline_distance(bean_outline, px / kDisc, py / kDisc) * kDisc;
            uint32_t c = bean < -2.9f ? kGameCubeItem : bean < 0.f ? 0xFFFFFFFFu : d < kTint ? (solid ? 0x2A2E35FFu : 0x00000066u) : 0u;
            if (framed && !c && d < kTint + 1.5f) c = 0x0000005Au;
            if (letter) {
                const float v = (py - letter_y) / height, u = (px - letter_x) / height + kSlant * v;
                c = art::over(c, 0xFFFFFFFFu, shape(u, v));
            }
            return c;
        });
    }
    // A, in the GameCube HUD's proportions of its disc (to the outside of the light rim): the teal fill
    // to 0.90, then a thin mostly opaque grey edge (about one GameCube pixel, 0.049; 65%, so it blends
    // into darker backgrounds and stands out on bright ones, as on the GameCube), and for the cluster's
    // A a see-through ring to 1.29 with a brighter band to 1.42. The plain A's disc is 27, the
    // cluster's 22.2 (so its ring ends at 31.5); its letter is 0.57 of the disc high. B: a disc of 24.4
    // with a light rim of 1.4 (to the GameCube's B next to its A), its letter 18.2 high.
    const float disc = ring ? 22.2f : face == 0 ? 27.f : 24.4f;
    const float height = face == 0 ? disc * 0.57f : 18.2f;
    const float inside = face == 0 ? disc * 0.90f : disc - 2.4f;
    const uint32_t fill = face == 0 ? kGameCubeA : kGameCubeB;
    const uint32_t rim = face == 0 ? 0xCEEFF3FFu : 0xF6CCC4FFu, ink = face == 0 ? 0x12665AFFu : 0x60211BFFu;
    return art::supersample(x, y, pixel, [&](float px, float py) -> uint32_t {
        const float d = std::hypot(px, py);
        uint32_t c;
        if (face == 0) {
            const uint32_t behind = ring && d < disc * 1.29f ? 0xFFFFFF66u : ring && d < disc * 1.42f ? 0xFFFFFF99u : 0u;
            c = d < inside ? fill : d < disc ? rim : d < disc * 1.049f ? art::over(behind, 0x65697AFFu, 0.65f) : behind;
        } else {
            c = d < inside ? fill : d < disc - 1.f ? rim : d < disc ? 0x9EB2B8FFu
              : framed && d < disc + 1.2f ? 0x0000005Au : 0u;
        }
        if (letter && d < inside) {
            const float v = py / height, u = px / height + kSlant * v;
            c = art::over(c, ink, shape(u, v));
        }
        return c;
    });
}

// The GameCube's parry A, its star in place of the disc: mint, black at its edge and shaded toward the
// lower right, with a larger letter. Eight spikes of 1.59 disc radii with curved valleys of 1.06;
// `ring`: over the cluster's see-through ring, which the spikes pass a little (kGameCubeStarScale).
inline uint32_t gamecube_star(bool ring, float x, float y, const LetterShape* glyph = nullptr, float pixel = 1.f) {
    constexpr float kDisc = 22.2f / kGameCubeStarScale, kTip = 1.59f * kDisc, kValley = 1.06f * kDisc;
    constexpr float kSlant = 0.2f, kPi = 3.14159265f;
    static const LetterShape stroke = stroke_letter('A');
    static const auto star = [] {
        std::vector<std::array<float, 2>> poly;
        constexpr int kSteps = 10;  // from a spike's tip to the valley beside it
        for (int i = 0; i < 16 * kSteps; ++i) {
            const int step = i % (2 * kSteps);
            const float t = float(step < kSteps ? step : 2 * kSteps - step) / kSteps;  // 0 tip, 1 valley
            const float r = kValley + (kTip - kValley) * std::pow(1.f - t, 2.4f), angle = i * kPi / (8 * kSteps);
            poly.push_back({r * std::cos(angle), r * std::sin(angle)});
        }
        return poly;
    }();
    const LetterShape& shape = glyph ? *glyph : stroke;
    return art::supersample(x, y, pixel, [&](float px, float py) -> uint32_t {
        const float d = std::hypot(px, py);
        uint32_t c = ring && d < kDisc * 1.29f ? 0xFFFFFF66u : ring && d < kDisc * 1.42f ? 0xFFFFFF99u : 0u;
        const float edge = d > kTip ? d - kTip : art::outline_distance(star, px, py);
        if (edge >= 0.f) return c;
        c = 0x000000FFu;
        if (edge < -2.4f) {
            // the bevel: narrow and light at the upper left, wide and dark at the lower right
            const float toward = d > 0 ? 0.5f + 0.5f * (px + py) * 0.7071f / d : 0.5f;
            const float bevel = std::clamp((edge + 2.4f) / (2.5f + 5.f * toward) + 1.f, 0.f, 1.f);
            c = art::over(kGameCubeStar, 0x000000FFu, bevel * (0.06f + 0.84f * toward * toward));
        }
        const float height = kDisc * 0.75f, v = py / height, u = px / height + kSlant * v;
        return art::over(c, 0x000000FFu, shape(u, v) * 0.59f);
    });
}

// L and R are curved plates in the GameCube R plate's outline (L mirrored), with a light rim;
// Z a purple bar along the cluster, its letter turned with it, or level (`flat`) outside the cluster;
// each with a faint dark edge.
inline uint32_t gamecube_shoulder_icon(int shoulder, float x, float y, const LetterShape* glyph = nullptr,
                                       float pixel = 1.f, bool flat = false) {
    const int code[4]={0,1,0,2}; // L, Z, L, R for the Wii U's L/R/ZL/ZR prompt panes.
    const int kind=code[shoulder&3];
    static const LetterShape strokes[3] = {stroke_letter('L'), stroke_letter('Z'), stroke_letter('R')};
    const LetterShape& shape = glyph ? *glyph : strokes[kind];
    const uint32_t fill = kind==1 ? kGameCubeZ : kGameCubeShoulder;
    const uint32_t rim = kind==1 ? 0xEBD6F7FFu : 0xD1D7E4FFu, ink = kind==1 ? 0xE3C8F2FFu : 0x34363BFFu;
    return art::supersample(x, y, pixel, [&](float px, float py) -> uint32_t {
        float distance, u, v;
        if (kind==1) {
            // 0.84 by 0.44 A radii, falling 45 degrees to the right, a tenth larger in the cluster; level
            // (`flat`) the same bar, its letter included, 1.2 times larger for the menus' smaller panes
            const float k = flat ? 1.f : 0.7071f, grow = flat ? 1.2f : 1.1f;
            // level, 1.9 lower: the pane sits a little above the item slot's centre
            const float bx = flat ? px : (px + py) * k, by = flat ? py - 1.9f : (py - px) * k;
            distance = art::rounded_box(bx, by, 21.6f * grow, 11.1f * grow, 3.9f * grow);
            const float letter = 15.1f * grow / 1.1f;
            u = bx / letter; v = by / letter;
        } else {
            // a half-size of 22.5, the letter 0.64 of it high
            constexpr float h = 22.5f;
            static const auto plate = art::outline(kGameCubeRPlate, 13);
            distance = art::outline_distance(plate, (kind==2 ? px : -px) / h, py / h) * h;
            u = (px - (kind==2 ? 0.1f : -0.1f)) / 14.4f; v = (py + 1.5f) / 14.4f;
        }
        const float border = kind==1 ? 2.2f : 2.75f;
        uint32_t c = distance < -border ? fill : distance < 0.f ? rim : distance < 1.2f ? 0x0000005Au : 0u;
        if (distance < -border) c = art::over(c, ink, shape(u, v));
        return c;
    });
}

// The GameCube's text badges, the compact buttons it drew in message text (not its HUD
// parts): a light shape with a thick black outline and a bold upright black letter, in that game's
// text-icon colours (without the drop shadow its dialogue text also had; the HD text has none). Measured in the badge's 24-texel units: discs of 11, X
// and Y beans in the controller's orientation (hollow side toward A; B-spline outlines in units of
// 12), squares of half-size 10.2 (L and R with their outer top corner rounded), letters 13.3 high
// and half a unit above the centre. Kinds: 0 A, 1 B, 2 X, 3 Y, 4 L,
// 5 R, 6 Z, 7 C-stick, 8 Start, 9 the parry A's star (eight spurs of 11.4 and gutters of 7.4 inside a thinner outline; the letter 10.6 high, narrower and centred).
enum GameCubeBadge { kBadgeA, kBadgeB, kBadgeX, kBadgeY, kBadgeL, kBadgeR, kBadgeZ, kBadgeCStick, kBadgeStart, kBadgeStar };
constexpr uint32_t kGameCubeBadgeColour[10] = {0x00FFB4FF, 0xFF3232FF, 0xC8C8C8FF, 0xC8C8C8FF, 0xC8C8C8FF,
                                              0xC8C8C8FF, 0xC896FFFF, 0xFFC832FF, 0xC8C8C8FF, 0x00FFB4FF};
constexpr float kGameCubeBadgeBeanX[8][2] = {{-0.3926f,-1.1006f},{0.4859f,-0.7911f},{0.7759f,-0.3233f},{0.9373f,0.5869f},
                                             {0.1994f,1.1344f},{-0.3200f,0.8924f},{-0.5495f,0.2003f},{-1.1072f,-0.4472f}};
constexpr float kGameCubeBadgeBeanY[8][2] = {{-0.1093f,-1.0356f},{0.8567f,-0.8582f},{0.8824f,-0.0612f},{0.3655f,0.3463f},
                                             {0.2254f,1.1510f},{-0.8388f,0.8886f},{-0.9049f,0.0131f},{-0.7050f,-0.5937f}};
// The cell's 64 units hold the badge at 2.4 per texel, centred (the beans reach 12.2 from it).
constexpr float kBadgeScale = 2.4f;

// The badge's signed distance (negative inside) at (tx, ty) texels from its centre.
inline float gamecube_badge_distance(int kind, float tx, float ty) {
    static const auto bean_x = art::outline(kGameCubeBadgeBeanX, 8), bean_y = art::outline(kGameCubeBadgeBeanY, 8);
    switch (kind) {
    case kBadgeX: return art::outline_distance(bean_x, tx / 12.f, ty / 12.f) * 12.f;
    case kBadgeY: return art::outline_distance(bean_y, tx / 12.f, ty / 12.f) * 12.f;
    case kBadgeL: case kBadgeR: {
        const bool outer = ty < 0 && (kind == kBadgeL ? tx < 0 : tx > 0);
        return art::rounded_box(tx, ty, 10.2f, 10.2f, outer ? 5.3f : 0.9f);
    }
    case kBadgeZ: return art::rounded_box(tx, ty, 10.2f, 10.2f, 1.8f);
    case kBadgeCStick: {
        // the stick's octagonal gate: short flat sides 10.8 out facing the axes, the rest rounded (by 8.4)
        static const auto gate = [] {
            std::vector<std::array<float, 2>> poly;
            for (int k = 0; k < 8; ++k) {
                const float angle = (k + 0.5f) * 0.785398f, r = 2.4f / 0.92388f;
                poly.push_back({r * std::cos(angle), r * std::sin(angle)});
            }
            return poly;
        }();
        return art::outline_distance(gate, tx, ty) - 8.4f;
    }
    case kBadgeStar: {
        static const auto star = [] {
            // Eight equal spurs that taper in a slight curve to a narrow blunt tip, and the gutters between them.
            constexpr float part[][2] = {{2.3f,7.5f},{1.05f,9.6f},{0.5f,11.4f},{0.5f,11.4f}};  // (side, out), to the tip
            constexpr int half = std::size(part), n = 2 * half + 1;
            float ctrl[8 * n][2];
            for (int k = 0; k < 8; ++k) {
                const float a = k * 0.785398f, b = a + 0.392699f;
                for (int m = 0; m < 2 * half; ++m) {
                    const bool first = m < half;
                    const float* q = part[first ? m : 2 * half - 1 - m];
                    const float out = q[1], side = first ? -q[0] : q[0];
                    ctrl[k * n + m][0] = out * std::cos(a) - side * std::sin(a);
                    ctrl[k * n + m][1] = out * std::sin(a) + side * std::cos(a);
                }
                ctrl[k * n + n - 1][0] = 7.4f * std::cos(b); ctrl[k * n + n - 1][1] = 7.4f * std::sin(b);
            }
            const auto poly = art::outline(ctrl, 8 * n, 4);
            return poly;
        }();
        return art::outline_distance(star, tx, ty) - 1.f;  // its outline lies outside the spurs
    }
    default: return std::hypot(tx, ty) - 11.f;
    }
}

// (x, y) is a pixel's top-left corner in the cell's 64-unit coordinates, `pixel` its side.
inline uint32_t gamecube_badge(int kind, float x, float y, const LetterShape* glyph = nullptr, float pixel = 1.f) {
    static const LetterShape strokes[10] = {stroke_letter('A'), stroke_letter('B'), stroke_letter('X'), stroke_letter('Y'),
                                           stroke_letter('L'), stroke_letter('R'), stroke_letter('Z'), stroke_letter(' '),
                                           stroke_letter('S'), stroke_letter('A')};
    const LetterShape& shape = glyph ? *glyph : strokes[kind];
    const bool squares = kind == kBadgeL || kind == kBadgeR || kind == kBadgeZ;
    const float line = kind == kBadgeStar ? 1.f : squares ? 1.1f : 1.45f;
    const uint32_t fill = kGameCubeBadgeColour[kind];
    return art::supersample(x, y, pixel, [&](float px, float py) -> uint32_t {
        const float tx = px / kBadgeScale, ty = py / kBadgeScale;
        const float d = gamecube_badge_distance(kind, tx, ty);
        if (d >= 0) return 0u;
        if (d > -line) return 0x000000FFu;
        uint32_t c = fill;
        if (kind == kBadgeCStick) {
            const float r = std::hypot(tx, ty);
            if (r > 4.6f && r < 5.5f) c = 0x000000FFu;
        } else {
            // the GameCube's badge letters are narrower than the HUD font's: condensed to 0.8 of its width
            const bool star = kind == kBadgeStar;
            const float high = star ? 10.6f : 13.f, u = tx / (high * (star ? 0.7f : 0.8f)), v = (ty + (star ? 0.f : 0.5f)) / high;
            c = art::over(c, 0x000000FFu, shape(u, v));
        }
        return c;
    });
}

}  // namespace button_glyphs
