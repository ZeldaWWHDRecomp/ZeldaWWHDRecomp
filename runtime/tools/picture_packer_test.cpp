// A mod stage's packed pictures (picture_packer.h): the surface is the one the game's GX2 library computes, the sizes are
// those the stage check counts with, soft shades stay soft, fine lines stay, transparent parts stay.
//   picture_packer_test PICTURE.png OUT.ppm   the packed picture as it will look, and what it lost
#include "mods/guest_png.h"
#include "mods/mod_stages_pictures.h"
#include "mods/picture_packer.h"
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <functional>
using namespace picture_packer;
namespace {
using Colour = std::array<double, 4>;
std::vector<uint8_t> picture(uint32_t w, uint32_t h, const std::function<Colour(double, double)>& at) {
    std::vector<uint8_t> out;
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x)
            for (double v : at(double(x), double(y))) out.push_back(uint8_t(std::lround(std::clamp(v, 0., 255.))));
    return out;
}
Loss show(const char* name, const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h, Packed* out = nullptr) {
    const auto start = std::chrono::steady_clock::now();
    const auto p = pack(rgba, w, h, true);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    const auto l = loss(rgba, p);
    std::printf("%s: %u x %u, %zu bytes, %.1f dB, texel %.2f, block %.2f%s, %.0f ms\n", name, w, h, p.image.size() + p.mips.size(), l.psnr, l.texel, l.block,
                l.visible ? " (visible)" : "", ms);
    if (out) *out = p;
    return l;
}
}
int main(int argc, char** argv) {
    if (argc == 3) {
        const std::filesystem::path path = argv[1];
        std::ifstream f(path, std::ios::binary);
        const std::vector<uint8_t> png{std::istreambuf_iterator<char>(f), {}};
        const auto in = guestmods::hud::decode_png(png);
        Packed p;
        show(path.filename().string().c_str(), in.rgba, in.width, in.height, &p);
        const auto out = unpack(p);
        std::ofstream ppm(argv[2], std::ios::binary);
        ppm << "P6\n" << in.width << " " << in.height << "\n255\n";
        for (size_t i = 0; i < out.size(); ++i)
            if (i % 4 != 3) ppm.put(char(out[i]));
        return 0;
    }
    // the stage check's sizes are the surfaces' own, for every size a picture may have
    const auto grey = [](double, double) { return Colour{90, 90, 90, 255}; };
    for (const auto& [w, h] : {std::pair{64u, 8u}, {64u, 64u}, {192u, 40u}, {128u, 1024u}, {1024u, 8u}, {512u, 384u}, {512u, 512u}, {960u, 1016u}})
        for (const bool alpha : {false, true}) {
            auto rgba = picture(w, h, grey);
            if (alpha) rgba[3] = 0;
            const auto p = pack(rgba, w, h, true);
            assert(p.levels == uint32_t(std::bit_width(std::max(w, h))) && p.tile_mode == 4 && p.format == (alpha ? 0x433u : 0x431u));
            assert(mod_stages::packed_bytes(w, h, alpha) == p.image.size() + p.mips.size() + 2 * 0x2000);
            for (uint32_t n = 0; n < p.levels; ++n) {
                const auto back = unpack(p, n);
                assert(back.size() == size_t(std::max(1u, w >> n)) * std::max(1u, h >> n) * 4);
                for (size_t i = 0; i < back.size(); i += 4) assert(std::abs(back[i] - 90) <= 1 && std::abs(back[i + 1] - 90) <= 1 && std::abs(back[i + 2] - 90) <= 1);
            }
        }
    assert(pack(picture(64, 12, grey), 64, 12, true).levels == 0 && pack(picture(96, 64, grey), 96, 64, true).levels == 0);
    // a dark blue wall's soft shade, with fine gold lines on it
    const auto shade = [](double x, double y) { return Colour{8 + 14 * y / 512 + 3 * std::sin(x / 90), 14 + 22 * y / 512, 40 + 48 * y / 512 + 6 * std::sin(x / 70), 255}; };
    Packed soft;
    const auto night = show("soft night blue", picture(512, 512, shade), 512, 512, &soft);
    assert(night.psnr > 44 && night.block < 1.5f && !night.visible);
    const auto lines = show("gold lines", picture(512, 512, [&](double x, double y) {
        const double d = std::fabs(std::fmod(x + y * .37, 47) - 20), k = std::clamp(1.6 - d, 0., 1.);
        Colour c = shade(x, y);
        const Colour gold{214, 172, 88, 255};
        for (size_t i = 0; i < 3; ++i) c[i] += (gold[i] - c[i]) * k;
        return c;
    }), 512, 512);
    assert(lines.psnr > 38);
    // two strong colours in every block can't be kept with two others between them: the report says so
    uint32_t seed = 1;
    const auto noise = show("noise", picture(256, 256, [&](double, double) {
        Colour c{0, 0, 0, 255};
        for (size_t i = 0; i < 3; ++i) c[i] = (seed = seed * 1664525 + 1013904223) >> 24;
        return c;
    }), 256, 256);
    assert(noise.visible);
    // transparent parts: clear stays clear, solid stays solid, a soft edge stays soft
    const auto leaf = picture(256, 256, [](double x, double y) { return Colour{70, 120 + y / 8, 60, std::clamp((90 - std::hypot(x - 128, y - 128)) * 12, 0., 255.)}; });
    Packed cut;
    show("a soft-edged disc", leaf, 256, 256, &cut);
    const auto back = unpack(cut);
    for (size_t i = 3; i < leaf.size(); i += 4) assert(std::abs(leaf[i] - back[i]) <= (leaf[i] % 255 ? 26 : 1));
    // a smaller copy is the average in linear light: half black, half white is a light grey
    const auto checker = pack(picture(64, 64, [](double x, double y) { const double v = int(x + y) % 2 ? 255 : 0; return Colour{v, v, v, 255}; }), 64, 64, true);
    assert(std::abs(unpack(checker, 1)[0] - 188) <= 3);
    assert(std::abs(unpack(pack(picture(64, 64, [](double x, double y) { const double v = int(x + y) % 2 ? 255 : 0; return Colour{v, v, v, 255}; }), 64, 64, false), 1)[0] - 128) <= 3);
    // the same picture gives the same bytes however many threads work on it
    const auto small = picture(128, 64, shade);
    const auto one = pack(small, 128, 64, true, 1), many = pack(small, 128, 64, true, 5);
    assert(one.image == many.image && one.mips == many.mips);
    const auto bytes = file(one, loss(small, one));
    assert(std::memcmp(bytes.data(), "WMPX", 4) == 0 && bytes.size() == 4 + 4 * (9 + 13 + 2 + 4) + one.image.size() + one.mips.size());
    std::puts("picture_packer: ok");
    return 0;
}
