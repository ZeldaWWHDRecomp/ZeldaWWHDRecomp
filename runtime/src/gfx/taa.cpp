// Temporal anti-aliasing: jitter (game thread) and cameras (render thread). See taa.h.
#include "taa.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

#include "../aspect.h"
#include "../framegen.h"
#include "../runtime.h"
#include "renderer.h"

namespace taa {
namespace {
// game thread
uint32_t g_proj = 0, g_phase = 0;
float g_baseX = 0, g_baseY = 0, g_wroteX = NAN, g_wroteY = NAN, g_jx = 0, g_jy = 0;
uint32_t bits(float f) { uint32_t v; std::memcpy(&v, &f, 4); return v; }
float halton(uint32_t i, uint32_t b) {
    float f = 1, r = 0;
    while (i > 0) {
        f /= float(b);
        r += f * float(i % b);
        i /= b;
    }
    return r;
}
// render thread
Camera g_cur, g_prev;
}  // namespace

void camera_drawn(uint32_t) {
    const uint32_t proj = aspect::g_hd_projection.load(std::memory_order_relaxed);
    if (!proj) return;
    const float ox = (float)ldf32(proj + 0xB0), oy = (float)ldf32(proj + 0xB4);
    // the game's own offset (a zoomed view sets it): what the jitter is added to
    if (proj != g_proj || bits(ox) != bits(g_wroteX) || bits(oy) != bits(g_wroteY)) g_baseX = ox, g_baseY = oy, g_proj = proj;
    if (!render::taa()) {
        if (g_wroteX == g_wroteX && bits(ox) == bits(g_wroteX) && bits(oy) == bits(g_wroteY)) {  // (turned off: the game's)
            stf32(proj + 0xB0, g_baseX);
            stf32(proj + 0xB4, g_baseY);
            st8(proj, 1);
        }
        g_wroteX = g_wroteY = NAN;
        g_jx = g_jy = 0;
        return;
    }
    // a sub-pixel of the picture as drawn (1280x720 x the internal resolution, x its width at another aspect)
    const float drawn = render::drawn_res_scale(), scale = drawn > 0 ? drawn : 1.0f;
    const float h = 720.0f * scale, w = h * aspect::game();
    const uint32_t i = (g_phase++ % 8) + 1;
    const float px = halton(i, 2) - 0.5f, py = halton(i, 3) - 0.5f;
    // mOffsetX moves the content left by that fraction of the width, mOffsetY down by that of the height
    g_jx = px / w, g_jy = py / h;
    g_wroteX = g_baseX - g_jx, g_wroteY = g_baseY + g_jy;
    stf32(proj + 0xB0, g_wroteX);
    stf32(proj + 0xB4, g_wroteY);
    st8(proj, 1);  // (mDirty: the matrices are made again with it)
}
void jitter(float& x, float& y) { x = g_jx, y = g_jy; }

void note_camera(const uint32_t* words, uint32_t n, uint64_t frame) {
    if (n < framegen::kCameraWords) return;
    float v[framegen::kCameraWords - 1];
    std::memcpy(v, words, sizeof v);
    g_prev = g_cur;
    Camera& c = g_cur;
    std::memcpy(c.eye, v, 12);
    std::memcpy(c.center, v + 3, 12);
    std::memcpy(c.up, v + 6, 12);
    c.znear = v[10], c.zfar = v[11], c.tanY = v[12], c.jx = v[13], c.jy = v[14];
    c.frame = frame;
    c.valid = c.tanY > 0 && c.zfar > c.znear;
    static const int log = getenv("WWHD_TAA_LOG") ? atoi(getenv("WWHD_TAA_LOG")) : 0;
    if (log >= 2) LOG("[taa] camera frame %llu eye %.1f %.1f %.1f center %.1f %.1f %.1f tan %.3f jitter %.5f %.5f", (unsigned long long)frame,
                      c.eye[0], c.eye[1], c.eye[2], c.center[0], c.center[1], c.center[2], c.tanY, c.jx, c.jy);
}
const Camera& current() { return g_cur; }
const Camera& previous() { return g_prev; }

bool reset(uint64_t) {
    if (!g_cur.valid || !g_prev.valid) return true;
    float step = 0, fa[3], fb[3], la = 0, lb = 0;
    for (int i = 0; i < 3; i++) {
        step += (g_cur.eye[i] - g_prev.eye[i]) * (g_cur.eye[i] - g_prev.eye[i]);
        fa[i] = g_prev.center[i] - g_prev.eye[i], fb[i] = g_cur.center[i] - g_cur.eye[i];
        la += fa[i] * fa[i], lb += fb[i] * fb[i];
    }
    float cosang = 1;
    if (la > 0 && lb > 0) cosang = (fa[0] * fb[0] + fa[1] * fb[1] + fa[2] * fb[2]) / std::sqrt(la * lb);
    // (the interpolation's cut: an eye step of 400 or more, a turn of 0.5 rad or more; a field of view jump)
    return std::sqrt(step) >= 400.0f || cosang < std::cos(0.5f) || std::fabs(g_cur.tanY - g_prev.tanY) > 0.2f * g_prev.tanY;
}

void view_projection(const Camera& c, float aspect, float vp[16]) {
    // view: right-handed look-at (camera looks along -z)
    float f[3] = {c.center[0] - c.eye[0], c.center[1] - c.eye[1], c.center[2] - c.eye[2]};
    float l = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (l < 1e-6f) l = 1;
    for (float& x : f) x /= l;
    float r[3] = {f[1] * c.up[2] - f[2] * c.up[1], f[2] * c.up[0] - f[0] * c.up[2], f[0] * c.up[1] - f[1] * c.up[0]};
    l = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
    if (l < 1e-6f) l = 1;
    for (float& x : r) x /= l;
    const float u[3] = {r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
    float view[16] = {r[0], u[0], -f[0], 0, r[1], u[1], -f[1], 0, r[2], u[2], -f[2], 0, 0, 0, 0, 1};  // column major
    view[12] = -(r[0] * c.eye[0] + r[1] * c.eye[1] + r[2] * c.eye[2]);
    view[13] = -(u[0] * c.eye[0] + u[1] * c.eye[1] + u[2] * c.eye[2]);
    view[14] = f[0] * c.eye[0] + f[1] * c.eye[1] + f[2] * c.eye[2];
    // projection: clip z -1 at near, 1 at far
    const float n = c.znear, fa = c.zfar;
    float p[16] = {};
    p[0] = 1.0f / (c.tanY * aspect);
    p[5] = 1.0f / c.tanY;
    // (the game's projection is OpenGL's, clip z -1..1, stored as depth (z + 1) / 2: the reprojection works with that)
    p[10] = (fa + n) / (n - fa);
    p[11] = -1;
    p[14] = 2 * n * fa / (n - fa);
    for (int col = 0; col < 4; col++)
        for (int row = 0; row < 4; row++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += p[k * 4 + row] * view[col * 4 + k];
            vp[col * 4 + row] = s;
        }
}

bool invert(const float m[16], float o[16]) {
    float inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    if (std::fabs(det) < 1e-20f) return false;
    det = 1.0f / det;
    for (int i = 0; i < 16; i++) o[i] = inv[i] * det;
    return true;
}
}  // namespace taa
