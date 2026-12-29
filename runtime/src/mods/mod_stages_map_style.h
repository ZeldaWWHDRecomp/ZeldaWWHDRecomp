// SPDX-License-Identifier: MPL-2.0
// Mod stages: a room of the dungeon map drawn the way Nintendo's dungeon maps draw theirs (mod_stages.cpp draws the
// map). The game's room pictures (layouts DungeonMapFloor_00..05, panes P_Room_NN) are luminance + alpha: a dark,
// pencil-hatched inside and a light band along the edge, coloured by the pane's material (black colour where the
// picture is dark, white colour where it is light). Their animation ColorRoom sets those colours: frame 5 for a
// room Link has been in (black 255 221 85, white 160 75 0 at alpha 180: sand with a brown edge), frame 0 for a room
// only the dungeon map shows (black 50 50 50 at alpha 0, white 0 0 0 at alpha 100: a faint grey shape).
//
// room_picture() turns the stage builder's picture of a room (its floor seen from above: any opaque pixel is floor)
// into such a picture: the inside hatched, a band along the floor's edge, a soft rim outside it, then coloured with
// one of those materials (in linear light, as the game's ui2d does, stored as sRGB). Pure code, unit-tested in
// mod_stages_test.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace mod_stages {

struct RoomColours {
    uint8_t black[4], white[4];
};
inline constexpr RoomColours kRoomVisited{{255, 221, 85, 0}, {160, 75, 0, 180}};
inline constexpr RoomColours kRoomUnvisited{{50, 50, 50, 0}, {0, 0, 0, 100}};

struct RoomPicture {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> rgba;
};

// The luminance + alpha picture (two bytes a pixel) of a builder picture: `scale` output pixels per input pixel
// (1..4), so a small room still gets a clean edge. The band is `band` output pixels wide, the rim outside it `rim`.
inline std::vector<uint8_t> room_shape(const uint8_t* rgba, uint32_t w, uint32_t h, uint32_t scale, uint32_t& ow, uint32_t& oh, int band = 3, int rim = 2) {
    scale = std::clamp<uint32_t>(scale, 1, 4);
    const int pad = rim + 1;  // room for the rim outside the floor
    ow = w * scale + 2 * pad, oh = h * scale + 2 * pad;
    const int W = int(ow), H = int(oh);
    std::vector<uint8_t> inside(size_t(W) * H, 0);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            // the floor's alpha sampled bilinearly, so an enlarged picture's edges are smooth, not stepped
            const float fx = (float(x - pad) + 0.5f) / float(scale) - 0.5f, fy = (float(y - pad) + 0.5f) / float(scale) - 0.5f;
            if (fx < -0.5f || fy < -0.5f || fx > float(w) - 0.5f || fy > float(h) - 0.5f) continue;
            const int ix = int(std::floor(fx)), iy = int(std::floor(fy));
            const float tx = fx - float(ix), ty = fy - float(iy);
            auto alpha = [&](int px, int py) {
                px = std::clamp(px, 0, int(w) - 1), py = std::clamp(py, 0, int(h) - 1);
                return float(rgba[(size_t(py) * w + px) * 4 + 3]);
            };
            const float a = (alpha(ix, iy) * (1 - tx) + alpha(ix + 1, iy) * tx) * (1 - ty) + (alpha(ix, iy + 1) * (1 - tx) + alpha(ix + 1, iy + 1) * tx) * ty;
            inside[size_t(y) * W + x] = a >= 128;
        }
    // chessboard distance to the other side (inside: to the nearest outside pixel; outside: to the nearest inside
    // one), up to `limit`
    const int limit = std::max(band, rim) + 1;
    auto distance = [&](bool want_inside) {
        std::vector<uint8_t> d(inside.size(), uint8_t(limit));
        for (size_t i = 0; i < inside.size(); ++i)
            if (bool(inside[i]) != want_inside) d[i] = 0;
        for (int pass = 1; pass < limit; ++pass)
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) {
                    uint8_t& v = d[size_t(y) * W + x];
                    if (v < uint8_t(limit)) continue;
                    bool near_edge = false;
                    for (int dy = -1; dy <= 1 && !near_edge; ++dy)
                        for (int dx = -1; dx <= 1; ++dx) {
                            const int nx = x + dx, ny = y + dy;
                            if (nx < 0 || ny < 0 || nx >= W || ny >= H) {
                                near_edge |= want_inside && pass == 1;  // the picture's border is outside
                                continue;
                            }
                            if (d[size_t(ny) * W + nx] == pass - 1) near_edge = true;
                        }
                    if (near_edge) v = uint8_t(pass);
                }
        return d;
    };
    const std::vector<uint8_t> din = distance(true), dout = distance(false);
    std::vector<uint8_t> la(size_t(W) * H * 2, 0);
    auto hash = [](int x, int y) {
        uint32_t v = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u;
        v = (v ^ (v >> 13)) * 1274126177u;
        return float((v ^ (v >> 16)) & 0xFFFF) / 65535.f;
    };
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const size_t i = size_t(y) * W + x;
            float l = 0, a = 0;
            if (inside[i]) {
                const int d = din[i];
                if (d <= band) {
                    l = 1.f - 0.15f * float(d - 1) / float(std::max(band, 1));  // the light band along the edge
                    a = 1;
                } else {
                    // pencil strokes: short diagonal lines of varying strength, as the game's hand-drawn rooms
                    const float stroke = 0.5f + 0.5f * std::sin((float(x) * 0.9f + float(y) * 1.4f) * 1.1f + hash(x / 3, y / 5) * 5.f);
                    l = 0.16f + 0.18f * stroke * hash(x / 2, y / 2) + 0.05f * hash(x, y);
                    a = 1;
                }
            } else {
                const int d = dout[i];
                if (d <= rim) {  // the soft rim just outside
                    l = 1;
                    a = 1.f - float(d) / float(rim + 1);
                }
            }
            la[i * 2] = uint8_t(std::lround(std::clamp(l, 0.f, 1.f) * 255));
            la[i * 2 + 1] = uint8_t(std::lround(std::clamp(a, 0.f, 1.f) * 255));
        }
    return la;
}

// A luminance + alpha picture coloured with a room material, as ui2d does (black + (white - black) * texel in linear
// light; alpha interpolated as it is), stored as sRGB.
inline RoomPicture colour_room(const std::vector<uint8_t>& la, uint32_t w, uint32_t h, const RoomColours& m) {
    auto to_srgb = [](float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - 0.055f; };
    RoomPicture out;
    out.width = w, out.height = h;
    out.rgba.resize(size_t(w) * h * 4);
    for (size_t i = 0; i < size_t(w) * h; ++i) {
        const float t = la[i * 2] / 255.f, ta = la[i * 2 + 1] / 255.f;
        for (int c = 0; c < 3; ++c) {
            const float v = std::clamp(m.black[c] / 255.f + (m.white[c] / 255.f - m.black[c] / 255.f) * t, 0.f, 1.f);
            out.rgba[i * 4 + c] = uint8_t(std::lround(to_srgb(v) * 255));
        }
        const float a = std::clamp(m.black[3] / 255.f + (m.white[3] / 255.f - m.black[3] / 255.f) * ta, 0.f, 1.f);
        out.rgba[i * 4 + 3] = uint8_t(std::lround(a * 255));
    }
    return out;
}

}  // namespace mod_stages
