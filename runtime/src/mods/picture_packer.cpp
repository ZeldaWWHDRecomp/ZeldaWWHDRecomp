// SPDX-License-Identifier: MPL-2.0
#include "picture_packer.h"
#include "Cafe/OS/libs/gx2/GX2_Surface.h"
#include "gx2_surface_calc.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <thread>

namespace picture_packer {
namespace {
using V3 = std::array<float, 3>;
float dot(const V3& a, const V3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// ---- how far apart two colours look -----------------------------------------------------------------------------
// Distances are taken between (brightness, blue against it, red against it). Brightness alone would let dark blue
// walls drift into grey or green, so the two differences count too.
struct Metric {
    std::array<V3, 3> rows;
    V3 operator()(const V3& c) const { return {dot(rows[0], c), dot(rows[1], c), dot(rows[2], c)}; }
};
Metric metric(bool srgb) {
    if (!srgb) return {{V3{.57735f, 0, 0}, V3{0, .57735f, 0}, V3{0, 0, .57735f}}};
    constexpr float r = .299f, g = .587f, b = .114f, k = .6f;
    return {{V3{r, g, b}, V3{-k * r, -k * g, k * (1 - b)}, V3{k * (1 - r), -k * g, -k * b}}};
}

// ---- one block's colours ----------------------------------------------------------------------------------------
using Ends = std::array<int, 6>;  // both ends as 5, 6 and 5 bits
constexpr int kTop[6] = {31, 63, 31, 31, 63, 31};
float wide(int v, int channel) { return float(channel % 3 == 1 ? v << 2 | v >> 4 : v << 3 | v >> 2); }
int narrow(float v, int channel) { return std::clamp(int(std::lround(v * float(kTop[channel]) / 255.f)), 0, kTop[channel]); }
uint32_t bits_of(const Ends& e, int at) { return uint32_t(e[size_t(at)]) << 11 | uint32_t(e[size_t(at + 1)]) << 5 | uint32_t(e[size_t(at + 2)]); }

struct Block {
    std::array<V3, 16> rgb, seen;  // the colours, and as the metric sees them
    std::array<float, 16> weight;
    float total = 0;
};
struct Fit {
    Ends ends{};
    bool four = true;
    uint32_t steps = 0;
    float error = 1e30f;
};
// How much the block's average counts against its texels: an average that is off shows as a tile in a soft shade, where
// the same error spread over single texels doesn't.
constexpr float kAverage = 1;

// the best step for every texel with these ends, then changes of single texels that bring the average closer
Fit choose(const Block& b, const Metric& m, Ends e, bool four) {
    uint32_t p = bits_of(e, 0), q = bits_of(e, 3);
    if (four ? p < q : p > q) {
        std::swap_ranges(e.begin(), e.begin() + 3, e.begin() + 3);
        std::swap(p, q);
    }
    Fit out{e, four, 0, 0};
    const int count = p == q ? 1 : four ? 4 : 3;
    V3 c[4], s[4];
    for (int k = 0; k < 3; ++k) {
        c[0][k] = wide(e[size_t(k)], k), c[1][k] = wide(e[size_t(k + 3)], k);
        c[2][k] = four ? (2 * c[0][k] + c[1][k]) / 3 : (c[0][k] + c[1][k]) / 2;
        c[3][k] = (c[0][k] + 2 * c[1][k]) / 3;
    }
    for (int j = 0; j < count; ++j) s[j] = m(c[j]);
    float d[16][4];
    uint8_t step[16];
    V3 off{};
    float sum = 0;
    for (int i = 0; i < 16; ++i) {
        float best = 1e30f;
        step[i] = 0;
        for (int j = 0; j < count; ++j) {
            const float x = b.seen[i][0] - s[j][0], y = b.seen[i][1] - s[j][1], z = b.seen[i][2] - s[j][2];
            d[i][j] = (x * x + y * y + z * z) * b.weight[i];
            if (d[i][j] < best) best = d[i][j], step[i] = uint8_t(j);
        }
        sum += best;
        for (int k = 0; k < 3; ++k) off[k] += b.weight[i] * (s[step[i]][k] - b.seen[i][k]);
    }
    const float share = kAverage / b.total;
    if (count > 1)
        for (int i = 0; i < 16; ++i)
            for (int j = 0; j < count; ++j) {
                if (j == step[i]) continue;
                V3 moved;
                for (int k = 0; k < 3; ++k) moved[k] = off[k] + b.weight[i] * (s[j][k] - s[step[i]][k]);
                if (d[i][j] - d[i][step[i]] + share * (dot(moved, moved) - dot(off, off)) < -1e-5f) {
                    sum += d[i][j] - d[i][step[i]];
                    off = moved, step[i] = uint8_t(j);
                }
            }
    out.error = sum + share * dot(off, off);
    for (int i = 0; i < 16; ++i) out.steps |= uint32_t(step[i]) << (2 * i);
    return out;
}

// the ends whose colour a third of the way is closest to each value
struct Thirds {
    uint8_t a[2][256], b[2][256];
    Thirds() {
        for (int wide6 = 0; wide6 < 2; ++wide6)
            for (int v = 0; v < 256; ++v) {
                float best = 1e30f;
                for (int x = 0; x <= kTop[wide6]; ++x)
                    for (int y = std::max(0, x - 6); y <= std::min(kTop[wide6], x + 6); ++y) {
                        const float p = wide(x, wide6), q = wide(y, wide6), d = std::fabs((2 * p + q) / 3 - float(v)) + .02f * std::fabs(p - q);
                        if (d < best) best = d, a[wide6][v] = uint8_t(x), b[wide6][v] = uint8_t(y);
                    }
            }
    }
};

// Every way to give the texels, in their order along the axis, to the 4 (or 3) colours; for each the ends with the least
// error. The axis is then that of the ends found, as long as it helps.
Fit clusters(const Block& b, const Metric& m, bool four, V3 axis) {
    Fit best;
    for (int round = 0; round < 6; ++round) {
        std::array<int, 16> order;
        std::array<float, 16> along;
        for (int i = 0; i < 16; ++i) order[i] = i, along[i] = dot(b.seen[i], axis);
        std::stable_sort(order.begin(), order.end(), [&](int x, int y) { return along[x] > along[y]; });
        float w[17] = {};
        V3 sums[17] = {};
        for (int i = 0; i < 16; ++i) {
            const int t = order[i];
            w[i + 1] = w[i] + b.weight[t];
            for (int k = 0; k < 3; ++k) sums[i + 1][k] = sums[i][k] + b.weight[t] * b.rgb[t][k];
        }
        float least = 1e30f;
        Ends ends{};
        auto attempt = [&](float aa, float ab, float bb, const V3& x, const V3& y) {
            const float det = aa * bb - ab * ab;
            if (det < 1e-4f) return;
            Ends e;
            V3 p, q;
            for (int k = 0; k < 3; ++k) {
                e[size_t(k)] = narrow(std::clamp((x[k] * bb - y[k] * ab) / det, 0.f, 255.f), k);
                e[size_t(k + 3)] = narrow(std::clamp((y[k] * aa - x[k] * ab) / det, 0.f, 255.f), k);
                p[k] = wide(e[size_t(k)], k), q[k] = wide(e[size_t(k + 3)], k);
            }
            const V3 sp = m(p), sq = m(q), sx = m(x), sy = m(y);
            const float error = aa * dot(sp, sp) + bb * dot(sq, sq) + 2 * (ab * dot(sp, sq) - dot(sp, sx) - dot(sq, sy));
            if (error < least) least = error, ends = e;
        };
        if (four) {
            for (int i = 0; i <= 16; ++i)
                for (int j = i; j <= 16; ++j)
                    for (int k = j; k <= 16; ++k) {
                        const float w0 = w[i], w1 = w[j] - w[i], w2 = w[k] - w[j], w3 = w[16] - w[k];
                        V3 x, y;
                        for (int c = 0; c < 3; ++c) {
                            const float s0 = sums[i][c], s1 = sums[j][c] - s0, s2 = sums[k][c] - sums[j][c];
                            x[c] = s0 + s1 * (2 / 3.f) + s2 * (1 / 3.f), y[c] = sums[16][c] - x[c];
                        }
                        attempt(w0 + w1 * (4 / 9.f) + w2 * (1 / 9.f), (w1 + w2) * (2 / 9.f), w3 + w2 * (4 / 9.f) + w1 * (1 / 9.f), x, y);
                    }
        } else {
            for (int i = 0; i <= 16; ++i)
                for (int j = i; j <= 16; ++j) {
                    const float w0 = w[i], w1 = w[j] - w[i], w2 = w[16] - w[j];
                    V3 x, y;
                    for (int c = 0; c < 3; ++c) x[c] = (sums[i][c] + sums[j][c]) / 2, y[c] = sums[16][c] - x[c];
                    attempt(w0 + w1 / 4, w1 / 4, w2 + w1 / 4, x, y);
                }
        }
        if (least > 1e29f) break;
        const Fit next = choose(b, m, ends, four);
        if (next.error >= best.error) break;
        best = next;
        V3 p, q;
        for (int k = 0; k < 3; ++k) p[k] = wide(ends[size_t(k)], k), q[k] = wide(ends[size_t(k + 3)], k);
        p = m(p), q = m(q);
        for (int k = 0; k < 3; ++k) axis[k] = p[k] - q[k];
        if (dot(axis, axis) < 1e-6f) break;
    }
    return best;
}

// the ends changed by single steps, alone and together, until nothing helps
Fit refine(const Block& b, const Metric& m, Fit f) {
    for (int round = 0; round < 24 && f.error > 0; ++round) {
        Fit best = f;
        auto attempt = [&](Ends e) {
            for (int k = 0; k < 6; ++k)
                if (e[size_t(k)] < 0 || e[size_t(k)] > kTop[k]) return;
            const Fit next = choose(b, m, e, f.four);
            if (next.error < best.error - 1e-5f) best = next;
        };
        for (int k = 0; k < 6; ++k)
            for (int s : {-1, 1}) {
                Ends e = f.ends;
                e[size_t(k)] += s;
                attempt(e);
                if (k >= 3) continue;
                for (int t : {-1, 1}) {
                    e = f.ends;
                    e[size_t(k)] += s, e[size_t(k + 3)] += t;
                    attempt(e);
                }
            }
        for (int at : {0, 3})
            for (int s : {-1, 1}) {
                Ends e = f.ends;
                for (int k = 0; k < 3; ++k) e[size_t(at + k)] += s * (k == 1 ? 2 : 1);
                attempt(e);
            }
        if (best.error >= f.error) break;
        f = best;
    }
    return f;
}

Fit colours(Block& b, const Metric& m, bool three) {
    static const Thirds thirds;
    b.total = 0;
    V3 mean{}, seen_mean{};
    for (int i = 0; i < 16; ++i) {
        b.seen[i] = m(b.rgb[i]);
        b.total += b.weight[i];
        for (int k = 0; k < 3; ++k) mean[k] += b.rgb[i][k] * b.weight[i], seen_mean[k] += b.seen[i][k] * b.weight[i];
    }
    for (int k = 0; k < 3; ++k) mean[k] /= b.total, seen_mean[k] /= b.total;
    Ends e;
    for (int k = 0; k < 3; ++k) {
        const int v = std::clamp(int(std::lround(mean[k])), 0, 255);
        e[size_t(k)] = thirds.a[k == 1][v], e[size_t(k + 3)] = thirds.b[k == 1][v];
    }
    Fit best = refine(b, m, choose(b, m, e, true));
    float cov[6] = {};
    for (int i = 0; i < 16; ++i) {
        const float x = b.seen[i][0] - seen_mean[0], y = b.seen[i][1] - seen_mean[1], z = b.seen[i][2] - seen_mean[2], w = b.weight[i];
        cov[0] += w * x * x, cov[1] += w * x * y, cov[2] += w * x * z, cov[3] += w * y * y, cov[4] += w * y * z, cov[5] += w * z * z;
    }
    if (cov[0] + cov[3] + cov[5] < 1e-3f) return best;
    // the covariance's main axis, from its largest row
    V3 axis = cov[0] >= cov[3] && cov[0] >= cov[5] ? V3{cov[0], cov[1], cov[2]} : cov[3] >= cov[5] ? V3{cov[1], cov[3], cov[4]} : V3{cov[2], cov[4], cov[5]};
    for (int n = 0; n < 12; ++n) {
        const V3 v{cov[0] * axis[0] + cov[1] * axis[1] + cov[2] * axis[2], cov[1] * axis[0] + cov[3] * axis[1] + cov[4] * axis[2],
                   cov[2] * axis[0] + cov[4] * axis[1] + cov[5] * axis[2]};
        const float length = std::sqrt(dot(v, v));
        if (length < 1e-12f) break;
        axis = {v[0] / length, v[1] / length, v[2] / length};
    }
    for (bool four : {true, false}) {
        if (!four && !three) continue;
        Fit f = clusters(b, m, four, axis);
        if (f.error > 1e29f) continue;
        f = refine(b, m, f);
        if (f.error < best.error) best = f;
    }
    return best;
}

void put_colours(uint8_t* out, const Fit& f) {
    const uint32_t p = bits_of(f.ends, 0), q = bits_of(f.ends, 3);
    out[0] = uint8_t(p), out[1] = uint8_t(p >> 8), out[2] = uint8_t(q), out[3] = uint8_t(q >> 8);
    for (int i = 0; i < 4; ++i) out[4 + i] = uint8_t(f.steps >> (8 * i));
}

// ---- one block's alpha ------------------------------------------------------------------------------------------
void alpha_steps(int a, int b, float (&p)[8]) {
    p[0] = float(a), p[1] = float(b);
    if (a > b)
        for (int i = 2; i < 8; ++i) p[i] = float((8 - i) * a + (i - 1) * b) / 7;
    else {
        for (int i = 2; i < 6; ++i) p[i] = float((6 - i) * a + (i - 1) * b) / 5;
        p[6] = 0, p[7] = 255;
    }
}
struct AlphaFit {
    int a = 0, b = 0;
    uint64_t steps = 0;
    float error = 1e30f;
};
AlphaFit choose_alpha(const std::array<float, 16>& v, int a, int b) {
    float p[8];
    alpha_steps(a, b, p);
    AlphaFit f{a, b, 0, 0};
    for (int i = 0; i < 16; ++i) {
        float best = 1e30f;
        uint64_t at = 0;
        for (int j = 0; j < 8; ++j)
            if (const float d = (v[i] - p[j]) * (v[i] - p[j]); d < best) best = d, at = uint64_t(j);
        f.error += v[i] <= 0 || v[i] >= 255 ? 8 * best : best;  // clear stays clear, solid stays solid
        f.steps |= at << (3 * i);
    }
    return f;
}
void put_alpha(uint8_t* out, const std::array<float, 16>& v) {
    int low = 255, high = 0, inner_low = 255, inner_high = 0;
    for (float f : v) {
        const int x = std::clamp(int(std::lround(f)), 0, 255);
        low = std::min(low, x), high = std::max(high, x);
        if (x > 0 && x < 255) inner_low = std::min(inner_low, x), inner_high = std::max(inner_high, x);
    }
    AlphaFit best = choose_alpha(v, high, low);
    if (inner_low <= inner_high) {
        const AlphaFit f = choose_alpha(v, inner_low, inner_high);  // clear and solid texels beside the soft ones
        if (f.error < best.error) best = f;
    }
    for (int round = 0; round < 16 && best.error > 0; ++round) {
        const AlphaFit from = best;
        for (int da = -2; da <= 2; ++da)
            for (int db = -2; db <= 2; ++db) {
                const int a = from.a + da, b = from.b + db;
                if (a < 0 || b < 0 || a > 255 || b > 255 || (a > b) != (from.a > from.b)) continue;
                const AlphaFit f = choose_alpha(v, a, b);
                if (f.error < best.error) best = f;
            }
        if (best.error >= from.error) break;
    }
    out[0] = uint8_t(best.a), out[1] = uint8_t(best.b);
    for (int i = 0; i < 6; ++i) out[2 + i] = uint8_t(best.steps >> (8 * i));
}

// ---- the surface ------------------------------------------------------------------------------------------------
struct Layout {
    GX2Surface surface;
    uint32_t block = 8;  // bytes
};
Layout layout(uint32_t width, uint32_t height, uint32_t format) {
    Layout l;
    std::memset(&l.surface, 0, sizeof l.surface);
    l.block = (format & 0x3F) == kBc1 ? 8 : 16;
    l.surface.dim = Latte::E_DIM::DIM_2D;
    l.surface.width = width, l.surface.height = height, l.surface.depth = 1, l.surface.numLevels = 14;
    l.surface.format = Latte::E_GX2SURFFMT(format);
    l.surface.resFlag = 1;
    l.surface.tileMode = Latte::E_GX2TILEMODE::TM_2D_TILED_THIN1;
    gx2calc::CalcSurfaceSizeAndAlignment(&l.surface);
    return l;
}
struct Level {
    uint32_t width, height, pitch, rows;
    Latte::E_HWTILEMODE mode;
    size_t at, size;  // in the image (level 0) or the mip data
};
Level level_of(Layout& l, uint32_t n) {
    LatteAddrLib::AddrSurfaceInfo_OUT info{};
    gx2calc::CalculateSurfaceInfo(&l.surface, n, &info);
    return {std::max(1u, uint32_t(l.surface.width) >> n), std::max(1u, uint32_t(l.surface.height) >> n), info.pitch, info.height, info.hwTileMode,
            n >= 2 ? size_t(uint32_t(l.surface.mipOffset[n - 1])) : 0, size_t(info.surfSize)};
}
size_t address(const Level& l, uint32_t x, uint32_t y, uint32_t block) {
    if (Latte::TM_IsMacroTiled(l.mode))
        return LatteAddrLib::ComputeSurfaceAddrFromCoordMacroTiled(x, y, 0, 0, block * 8, l.pitch, l.rows, 1, l.mode, false, 0, 0);
    return LatteAddrLib::ComputeSurfaceAddrFromCoordMicroTiled(x, y, 0, block * 8, l.pitch, l.rows, l.mode, false);
}
Layout layout_of(const Packed& p) { return layout(p.width, p.height, p.format); }

// `picture`: RGBA as floats, 0 to 255 in the stored colour space
void encode(const std::vector<float>& picture, const Level& l, uint32_t block, const Metric& m, unsigned threads, std::vector<uint8_t>& data) {
    const uint32_t columns = (l.width + 3) / 4, rows = (l.height + 3) / 4;
    const bool alpha = block == 16;
    std::atomic<uint32_t> next{0};
    auto work = [&] {
        for (uint32_t by; (by = next.fetch_add(1)) < rows;)
            for (uint32_t bx = 0; bx < columns; ++bx) {
                Block b;
                std::array<float, 16> a;
                for (uint32_t i = 0; i < 16; ++i) {
                    const uint32_t x = std::min(bx * 4 + i % 4, l.width - 1), y = std::min(by * 4 + i / 4, l.height - 1);
                    const float* t = &picture[(size_t(y) * l.width + x) * 4];
                    b.rgb[i] = {t[0], t[1], t[2]};
                    a[i] = t[3];
                    b.weight[i] = alpha ? std::max(t[3] / 255, .05f) : 1;  // a clear texel's colour hardly counts
                }
                uint8_t* out = &data[l.at + address(l, bx, by, block)];
                if (alpha) put_alpha(out, a), out += 8;
                put_colours(out, colours(b, m, !alpha));
            }
    };
    threads = std::min(threads, rows);
    std::vector<std::thread> helpers;
    for (unsigned n = 1; n < threads; ++n) helpers.emplace_back(work);
    work();
    for (auto& t : helpers) t.join();
}

float to_linear(float v) { return v /= 255, v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f); }
float to_srgb(float v) { return 255 * (v <= .0031308f ? 12.92f * v : 1.055f * std::pow(v, 1 / 2.4f) - .055f); }
// the next smaller copy, each texel the average of those it covers (as stage_builder.py mip_chain)
std::vector<float> half(const std::vector<float>& in, uint32_t w, uint32_t h) {
    const uint32_t dw = std::max(1u, w / 2), dh = std::max(1u, h / 2);
    std::vector<float> out(size_t(dw) * dh * 4);
    for (uint32_t y = 0; y < dh; ++y)
        for (uint32_t x = 0; x < dw; ++x) {
            const uint32_t x0 = x * w / dw, x1 = (x + 1) * w / dw, y0 = y * h / dh, y1 = (y + 1) * h / dh;
            float sum[4] = {};
            for (uint32_t yy = y0; yy < y1; ++yy)
                for (uint32_t xx = x0; xx < x1; ++xx)
                    for (int k = 0; k < 4; ++k) sum[k] += in[(size_t(yy) * w + xx) * 4 + size_t(k)];
            for (int k = 0; k < 4; ++k) out[(size_t(y) * dw + x) * 4 + size_t(k)] = sum[k] / float((x1 - x0) * (y1 - y0));
        }
    return out;
}
V3 oklab(const float* rgb) {
    const float r = to_linear(rgb[0]), g = to_linear(rgb[1]), b = to_linear(rgb[2]);
    const float l = std::cbrt(.4122214708f * r + .5363325363f * g + .0514459929f * b), m = std::cbrt(.2119034982f * r + .6806995451f * g + .1073969566f * b),
                s = std::cbrt(.0883024619f * r + .2817188376f * g + .6299787005f * b);
    return {.2104542553f * l + .7936177850f * m - .0040720468f * s, 1.9779984951f * l - 2.4285922050f * m + .4505937099f * s,
            .0257774f * l + .7827717662f * m - .8086757660f * s};
}
float apart(const float* a, const float* b) {
    const V3 x = oklab(a), y = oklab(b), d{x[0] - y[0], x[1] - y[1], x[2] - y[2]};
    return 100 * std::sqrt(dot(d, d));
}
float exceeded_by_one_in_a_hundred(std::vector<float>& v) {
    if (v.empty()) return 0;
    const auto at = v.begin() + std::ptrdiff_t(v.size() * 99 / 100);
    std::nth_element(v.begin(), at, v.end());
    return *at;
}
}

Packed pack(std::span<const uint8_t> rgba, uint32_t width, uint32_t height, bool srgb, unsigned threads) {
    Packed out;
    if (width < 64 || width > kMaxSide || width % 64 || height < 8 || height > kMaxSide || height % 8 || rgba.size() != size_t(width) * height * 4) return out;
    if (!threads) threads = std::clamp(std::thread::hardware_concurrency(), 1u, 8u);
    out.width = width, out.height = height;
    out.format = (has_alpha(rgba) ? kBc3 : kBc1) | (srgb ? kSrgb : 0);
    Layout l = layout_of(out);
    const GX2Surface& s = l.surface;
    out.levels = s.numLevels, out.tile_mode = uint32_t(s.tileMode.value()), out.swizzle = s.swizzle, out.alignment = s.alignment, out.pitch = s.pitch;
    for (size_t k = 0; k < out.mip_offsets.size(); ++k) out.mip_offsets[k] = s.mipOffset[k];
    out.image.assign(uint32_t(s.imageSize), 0), out.mips.assign(uint32_t(s.mipSize), 0);
    const Metric m = metric(srgb);
    float linear[256];
    for (int i = 0; i < 256; ++i) linear[i] = srgb ? to_linear(float(i)) : float(i) / 255;
    std::vector<float> shown(rgba.begin(), rgba.end()), level(rgba.size());
    for (size_t i = 0; i < rgba.size(); ++i) level[i] = i % 4 == 3 ? float(rgba[i]) / 255 : linear[rgba[i]];
    encode(shown, level_of(l, 0), l.block, m, threads, out.image);
    for (uint32_t n = 1, w = width, h = height; n < out.levels; ++n) {
        level = half(level, w, h);
        const Level at = level_of(l, n);
        w = at.width, h = at.height;
        shown.resize(level.size());
        for (size_t i = 0; i < level.size(); ++i) shown[i] = std::clamp(i % 4 == 3 || !srgb ? level[i] * 255 : to_srgb(level[i]), 0.f, 255.f);
        encode(shown, at, l.block, m, threads, out.mips);
    }
    return out;
}

std::vector<uint8_t> unpack(const Packed& p, uint32_t level) {
    if (level >= p.levels) return {};
    Layout layout = layout_of(p);
    const Level l = level_of(layout, level);
    const auto& data = level ? p.mips : p.image;
    std::vector<uint8_t> out(size_t(l.width) * l.height * 4);
    for (uint32_t y = 0; y < l.height; ++y)
        for (uint32_t x = 0; x < l.width; ++x) {
            const uint8_t* b = &data[l.at + address(l, x / 4, y / 4, layout.block)];
            uint8_t* o = &out[(size_t(y) * l.width + x) * 4];
            const uint32_t i = y % 4 * 4 + x % 4;
            o[3] = 255;
            if (layout.block == 16) {
                float a[8];
                alpha_steps(b[0], b[1], a);
                uint64_t steps = 0;
                for (int k = 0; k < 6; ++k) steps |= uint64_t(b[2 + k]) << (8 * k);
                o[3] = uint8_t(std::lround(a[steps >> (3 * i) & 7]));
                b += 8;
            }
            const int ends[2] = {b[0] | b[1] << 8, b[2] | b[3] << 8};
            const bool four = layout.block == 16 || ends[0] > ends[1];
            const unsigned step = b[4 + i / 4] >> (2 * (i % 4)) & 3;
            for (int k = 0; k < 3; ++k) {
                const int shift = k == 0 ? 11 : k == 1 ? 5 : 0;
                const float u = wide(ends[0] >> shift & kTop[k], k), v = wide(ends[1] >> shift & kTop[k], k);
                const float c = step == 0 ? u : step == 1 ? v : four ? (step == 2 ? (2 * u + v) / 3 : (u + 2 * v) / 3) : step == 2 ? (u + v) / 2 : 0;
                o[k] = uint8_t(std::lround(c));
            }
            if (!four && step == 3) o[3] = 0;
        }
    return out;
}

Loss loss(std::span<const uint8_t> rgba, const Packed& p) {
    Loss out;
    const auto after = unpack(p);
    if (after.size() != rgba.size() || rgba.empty()) return out;
    double error = 0, weights = 0;
    std::vector<float> texels, blocks;
    texels.reserve(rgba.size() / 4), blocks.reserve(rgba.size() / 64);
    for (uint32_t by = 0; by < p.height; by += 4)
        for (uint32_t bx = 0; bx < p.width; bx += 4) {
            float a[3] = {}, b[3] = {}, seen = 0;
            for (uint32_t y = by; y < by + 4; ++y)
                for (uint32_t x = bx; x < bx + 4; ++x) {
                    const size_t i = (size_t(y) * p.width + x) * 4;
                    if (!rgba[i + 3]) continue;  // a clear texel isn't seen
                    float u[3], v[3];
                    for (size_t k = 0; k < 3; ++k) {
                        u[k] = rgba[i + k], v[k] = after[i + k];
                        a[k] += u[k], b[k] += v[k];
                        error += double(u[k] - v[k]) * double(u[k] - v[k]);
                    }
                    weights += 3, ++seen;
                    texels.push_back(apart(u, v));
                }
            if (!seen) continue;
            for (int k = 0; k < 3; ++k) a[k] /= seen, b[k] /= seen;
            blocks.push_back(apart(a, b));
        }
    out.psnr = error > 0 ? std::min(99.f, float(10 * std::log10(255. * 255. * weights / error))) : 99;
    out.texel = exceeded_by_one_in_a_hundred(texels), out.block = exceeded_by_one_in_a_hundred(blocks);
    out.visible = out.texel > 5 || out.block > 1.5f;
    return out;
}

std::vector<uint8_t> file(const Packed& p, const Loss& l) {
    std::vector<uint8_t> out;
    auto word = [&](uint32_t v) {
        for (int k = 0; k < 4; ++k) out.push_back(uint8_t(v >> (8 * k)));
    };
    auto number = [&](float v) {
        uint32_t bits;
        std::memcpy(&bits, &v, 4);
        word(bits);
    };
    for (char c : {'W', 'M', 'P', 'X'}) out.push_back(uint8_t(c));
    for (uint32_t v : {kVersion, p.width, p.height, p.format, p.levels, p.tile_mode, p.swizzle, p.alignment, p.pitch}) word(v);
    for (uint32_t v : p.mip_offsets) word(v);
    word(uint32_t(p.image.size())), word(uint32_t(p.mips.size()));
    number(l.psnr), number(l.texel), number(l.block), word(l.visible);
    out.insert(out.end(), p.image.begin(), p.image.end());
    out.insert(out.end(), p.mips.begin(), p.mips.end());
    return out;
}
}
