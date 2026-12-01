// SPDX-License-Identifier: MPL-2.0
// The GameCube player model converter (runtime/src/gcmodel, from GreenNaugahyde/ZeldaWWHDRecompAndroid) on synthetic
// files made here (gcmodel_synth.h): containers, textures, tiling, a J3D model converted onto a small HD BFRES, and
// damaged inputs (they fail with an error, never a crash).
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>

#include "gcmodel/gcm_image.h"
#include "gcmodel/gcm_io.h"
#include "gcmodel/gcm_j3d.h"
#include "gcmodel/gcmodel.h"
#include "gcmodel_synth.h"
#include "mods/player_models_core.h"

using namespace gcmodel;
namespace s = gcmsynth;
using s::Scene;
using s::scene;
static s::J3DModel gc_model() { return s::test_gc_model(); }
static Bytes hd_bfres() { return s::test_hd_bfres(); }

static int g_fail = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); \
            g_fail++;                                                    \
        }                                                                \
    } while (0)

static bool approx(double a, double b, double eps = 1e-3) { return std::fabs(a - b) < eps; }

static size_t surface_size(uint32_t fmt, int w, int h, uint32_t tm) { return gx2_surface_size(fmt, w, h, tm); }

static Image solid(int w, int h, uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    Image im(w, h);
    for (int i = 0; i < w * h; i++) im.px[i * 4] = r, im.px[i * 4 + 1] = g, im.px[i * 4 + 2] = b, im.px[i * 4 + 3] = a;
    return im;
}

static void containers() {
    std::mt19937 rng(1);
    Bytes data(70000);
    for (size_t i = 0; i < data.size(); i++) data[i] = (uint8_t)(i % 97 < 50 ? i % 7 : rng());
    const Bytes y = yaz0_encode(data, 0x80);
    CHECK(y.size() < data.size());
    CHECK(be32(&y[8]) == 0x80);
    CHECK(yaz0_decode(y) == data);
    const Bytes sarc = s::sarc({{"a.bin", Bytes(10, 1)}, {"Link.szs", Bytes(300, 2)}, {"z", Bytes(5, 3)}});
    auto files = sarc_read(sarc);
    CHECK(files.size() == 3 && files["Link.szs"] == Bytes(300, 2) && files["z"] == Bytes(5, 3));
    const Bytes repl = sarc_replace(sarc, {{"Link.szs", Bytes(1000, 9)}});
    files = sarc_read(repl);
    CHECK(files["Link.szs"] == Bytes(1000, 9) && files["a.bin"] == Bytes(10, 1) && files["z"] == Bytes(5, 3));
    CHECK(link_szs(repl) == Bytes(1000, 9));
    std::string err;
    CHECK(assemble(sarc, Bytes(7, 4), err).size() > 0 && err.empty());
    const Bytes arc = s::rarc({{"cl.bdl", Bytes(64, 5)}, {"x.bti", Bytes(33, 6)}});
    auto a = rarc_read(arc);
    CHECK(a.size() == 2 && a["cl.bdl"] == Bytes(64, 5) && a["x.bti"] == Bytes(33, 6));
    CHECK(rarc_read(yaz0_encode(arc, 0)) == a);
    // damaged headers: errors
    bool threw = false;
    try {
        Bytes bad = y;
        put32(&bad[4], 0xFFFFFFF0);
        yaz0_decode(bad);
    } catch (const Error&) {
        threw = true;
    }
    CHECK(threw);
    threw = false;
    try {
        Bytes bad = sarc;
        put16(&bad[0x14 + 6], 0x7FFF);
        sarc_read(bad);
    } catch (const Error&) {
        threw = true;
    }
    CHECK(threw);
}

static void textures() {
    // BC1/BC3/BC4/BC5 of flat colours come back as they went in
    const Image red = solid(16, 16, 255, 0, 0);
    Image back = bc_decode(0x31, 16, 16, bc_encode(0x31, red));
    CHECK(back.px[0] == 255 && back.px[1] == 0 && back.px[2] == 0);
    const Image half = solid(8, 8, 10, 200, 30, 128);
    back = bc_decode(0x33, 8, 8, bc_encode(0x33, half));
    CHECK(std::abs(back.px[3] - 128) <= 2 && std::abs(back.px[1] - 200) <= 4);
    back = bc_decode(0x34, 8, 8, bc_encode(0x34, solid(8, 8, 77, 0, 0)));
    CHECK(std::abs(back.px[0] - 77) <= 1);
    back = bc_decode(0x35, 8, 8, bc_encode(0x35, solid(8, 8, 40, 220, 0)));
    CHECK(std::abs(back.px[0] - 40) <= 1 && std::abs(back.px[1] - 220) <= 1);
    // resizing keeps a flat picture flat
    const Image big = upscale_sharp(solid(8, 8, 12, 34, 56), 32, 32);
    CHECK(big.w == 32 && big.px[(5 * 32 + 7) * 4 + 1] == 34);
    CHECK(resize_lanczos(red, 4, 4).px[0] == 255 && resize_box(red, 2, 2).px[0] == 255);
    // GX2 tiling: tile then untile level 0 gives the blocks back (linear, 1D and 2D tiled, with a swizzle)
    for (uint32_t tm : {1u, 2u, 4u})
        for (uint32_t sw : {0u, 0x100u, 0x600u}) {
            Image grad(64, 64);
            for (int i = 0; i < 64 * 64; i++) grad.px[i * 4] = (uint8_t)i, grad.px[i * 4 + 1] = (uint8_t)(i >> 6), grad.px[i * 4 + 3] = 255;
            const Bytes lin = bc_encode(0x31, grad);
            Bytes img, mip;
            const size_t sz = surface_size(0x31, 64, 64, tm);
            gx2_tile(0x31, 64, 64, 1, tm, sw, lin, img, mip, sz, 0);
            CHECK(img.size() == sz);
            CHECK(gx2_untile_level0(0x31, 64, 64, tm, sw, img.data(), img.size()) == lin);
        }
    // see-through texels take the nearest visible colour
    Image cut = solid(8, 8, 0, 255, 0);
    for (int x = 4; x < 8; x++)
        for (int y = 0; y < 8; y++) cut.at(x, y)[3] = 0, cut.at(x, y)[1] = 0;
    const Image filled = bleed(cut, {}, nullptr);
    CHECK(filled.at(7, 3)[1] == 255 && filled.at(7, 3)[3] == 255);
    // UV coverage of a triangle
    const auto cov = raster_uv({{{{0, 0}, {1, 0}, {0, 1}}}}, 8, 8);
    CHECK(cov.size() == 64 && cov[0] && !cov[63]);
}

struct Out {
    Bytes f;
    uint32_t u32(size_t o) const { return be32(&f[o]); }
    uint16_t u16(size_t o) const { return be16(&f[o]); }
    float f32(size_t o) const { return bef32(&f[o]); }
    size_t rel(size_t o) const { return (size_t)((int64_t)o + (int32_t)u32(o)); }
    size_t entry(size_t g, int i) const { return rel(g + 8 + 16 * (i + 1) + 12); }
};

static void j3d_reader() {
    const Model m(s::j3d(gc_model()));
    CHECK(m.joints.size() == 2 && m.joints[1].name == "arm" && m.joints[1].parent == 0);
    CHECK(approx(m.joints[1].world[1][3], 10));
    CHECK(m.shapes.size() == 2 && m.shapes[0].tris.size() == 3 && m.shapes[1].material == 1);
    CHECK(m.materialNames.size() == 2 && m.materialNames[0] == "body");
    CHECK(m.textures.count("testtex") && m.textures.at("testtex").rgba[0] == 255);
    // rigid vertex on the arm: (1,0,0) in the arm's space = (1,10,0); weighted one stays as stored
    const Vec3 p = m.position(m.shapes[0].tris[0][0]);
    CHECK(approx(p[0], 1) && approx(p[1], 10));
    const Vec3 q = m.position(m.shapes[0].tris[1][0]);
    CHECK(approx(q[1], 10));
}

static void convert_scene() {
    const Scene sc = scene();
    Bytes szs;
    std::vector<int> steps;
    const Result r = convert(sc.arc, sc.pack, szs, [&](int pc, const std::string&) { steps.push_back(pc); });
    if (!r.error.empty()) fprintf(stderr, "convert: %s\n", r.error.c_str());
    CHECK(r.error.empty());
    CHECK(!steps.empty() && steps.back() == 100);
    CHECK(r.report.find("model cl") != std::string::npos && r.report.find("texture testtex") != std::string::npos);
    CHECK(szs.size() > 16 && !memcmp(szs.data(), "Yaz0", 4) && be32(&szs[8]) == 0x2000);
    auto files = sarc_read(yaz0_decode(szs));
    CHECK(files.count("Link.bfres"));
    const Bytes orig = hd_bfres();
    Out o{files["Link.bfres"]};
    CHECK(o.f.size() > orig.size());           // new buffers appended
    CHECK(o.u32(0xC) == o.f.size());
    CHECK(!memcmp(o.f.data(), orig.data(), 0xC));  // the header's start as it was (then the file size)
    const size_t fm = o.entry(o.rel(0x20), 0);
    const size_t vbl = o.rel(fm + 16), shapes = o.rel(fm + 20);
    // body: 2 weights; the GameCube vertices (unique per index set): 0/3/4 on the arm, 1 weighted, 0/3/5 on the root
    {
        const size_t so = o.entry(shapes, 0), vb = vbl;
        const uint32_t n = o.u32(vb + 8);
        CHECK(n == 7);
        const size_t bl = o.rel(vb + 0x18), data = o.rel(bl + 0x14);
        const int stride = o.u16(bl + 0xC);
        CHECK(data >= orig.size() && stride == 12 + 12 + 8 + 8 + 8);
        CHECK(o.u32(bl + 4) == n * stride);
        // first vertex: GameCube (1,10,0) on the arm (10 up) -> HD's arm (20 up): (1,20,0), index arm's smooth 1, weight 1
        CHECK(approx(o.f32(data), 1) && approx(o.f32(data + 4), 20) && approx(o.f32(data + 8), 0));
        CHECK(o.u32(data + 32) == 1 && approx(o.f32(data + 40), 1) && approx(o.f32(data + 44), 0));
        // its UV (0,0)
        CHECK(approx(o.f32(data + 24), 0) && approx(o.f32(data + 28), 0));
        // the weighted vertex (fourth unique: tri 2's first): 1/4 at (0,10,0) + 3/4 at (0,20,0) = (0,17.5,0), arm first
        const size_t w = data + 3 * stride;
        CHECK(approx(o.f32(w + 4), 17.5));
        CHECK(o.u32(w + 32) == 1 && o.u32(w + 36) == 0 && approx(o.f32(w + 40), 0.75) && approx(o.f32(w + 44), 0.25));
        // indices: 3 triangles, u32, the winding turned (0,2,1)
        const size_t mesh = o.rel(so + 0x24), ib = o.rel(mesh + 0x14), id = o.rel(ib + 0x14);
        CHECK(o.u32(mesh + 8) == 9 && o.u32(ib + 4) == 36);
        CHECK(o.u32(id) == 0 && o.u32(id + 4) == 2 && o.u32(id + 8) == 1);
        // skin bones: root and arm
        CHECK(o.u16(so + 0x14) == 2);
        // a bounding radius
        CHECK(o.f32(so + 0x1C) > 1);
    }
    // hat: rigid on the arm: GameCube (0,1,0) in the arm's space -> HD model (0,21,0) -> the arm's space again (0,1,0)
    {
        const size_t so = o.entry(shapes, 1), vb = vbl + 0x20;
        CHECK(o.u32(vb + 8) == 3);
        const size_t bl = o.rel(vb + 0x18), data = o.rel(bl + 0x14);
        CHECK(approx(o.f32(data), 0) && approx(o.f32(data + 4), 1) && approx(o.f32(data + 8), 0));
        const size_t mesh = o.rel(so + 0x24), ib = o.rel(mesh + 0x14);
        CHECK(o.u32(mesh + 8) == 3 && o.u32(ib + 4) == 6);  // u16 indices
    }
    // texture: same header, red where it was white, written in place
    {
        const size_t t = o.entry(o.rel(0x24), 0), ot = t;
        CHECK(o.rel(t + 0xB0) == (size_t)((int64_t)ot + 0xB0 + (int32_t)be32(&orig[ot + 0xB0])));
        const size_t img = o.rel(t + 0xB0);
        const Bytes lin = gx2_untile_level0(0x31, 16, 16, 4, 0, &o.f[img], o.u32(t + 0x24));
        const Image px = bc_decode(0x31, 16, 16, lin);
        CHECK(px.px[0] > 240 && px.px[1] < 16 && px.px[2] < 16);
        CHECK(!memcmp(&o.f[t], &orig[t], 0xB0));
    }
    // the pack around it
    std::string err;
    const Bytes pack = assemble(sc.pack, szs, err);
    CHECK(err.empty() && link_szs(pack) == szs && sarc_read(pack).at("Other.szs") == Bytes(40, 7));
}

// ---- #783: textures painted over in a converted part, and a casual texture left for the original body

static s::J3DTexture flat_tex(const std::string& name, int w, int h, uint8_t r, uint8_t g, uint8_t b) {
    s::J3DTexture t;
    t.name = name, t.w = w, t.h = h;
    for (int i = 0; i < w * h; i++) t.rgba.insert(t.rgba.end(), {r, g, b, 255});
    return t;
}

static s::HDTexture flat_hd(const std::string& name, uint8_t v) {
    s::HDTexture t;
    t.name = name;
    Image im = solid(16, 16, v, v, v);
    const Bytes lin = bc_encode(0x31, im);
    Bytes mip;
    gx2_tile(0x31, 16, 16, 1, 4, 0, lin, t.image, mip, surface_size(0x31, 16, 16, 4), 0);
    return t;
}

// the test model with its body textured `body` and the hat with `hat`; `extra` more textures in TEX1 (a family's
// other frames, as in Link's eyes: only the first is on a material, an animation swaps the rest in)
static s::J3DModel model_with(const s::J3DTexture& body, const s::J3DTexture& hat, const std::vector<s::J3DTexture>& extra) {
    s::J3DModel m = gc_model();
    m.textures = {body, hat};
    for (auto& t : extra) m.textures.push_back(t);
    m.materialTexture = {0, 1};
    return m;
}

static Bytes hd_with(const std::vector<std::pair<std::string, std::vector<std::string>>>& materials,
                     const std::vector<s::HDTexture>& textures) {
    s::HDModel cl;
    cl.name = "cl";
    cl.bones = {{"root", -1, 0, -1, {0, 0, 0}}, {"arm", 0, 1, 0, {0, 20, 0}}};
    s::HDShape body;
    body.name = "body__skin";
    body.material = 0, body.bone = 0, body.skin = 2, body.vertices = 4, body.indexFormat = 9;
    body.attrs = {{"_p0", 0x811}, {"_n0", 0x811}, {"_u0", 0x80D}, {"_i0", 0x10C}, {"_w0", 0x80D}};
    s::HDShape hat;
    hat.name = "hat";
    hat.material = 1, hat.bone = 1, hat.skin = 0, hat.vertices = 3, hat.indexFormat = 0;
    hat.attrs = {{"_p0", 0x811}, {"_u0", 0x80D}};
    cl.shapes = {body, hat};
    cl.materials = materials;
    return s::bfres({cl}, textures);
}

// converts and gives each HD texture's first texel (after the conversion) by name
static std::map<std::string, std::array<int, 3>> convert_texels(const Bytes& hd, const Bytes& arc, std::string& report) {
    const Bytes pack = s::sarc({{"Link.szs", yaz0_encode(s::sarc({{"Link.bfres", hd}}), 0x2000)}});
    Bytes szs;
    const Result r = convert(arc, pack, szs);
    if (!r.error.empty()) fprintf(stderr, "convert: %s\n", r.error.c_str());
    CHECK(r.error.empty());
    report = r.report;
    std::map<std::string, std::array<int, 3>> out;
    if (!r.error.empty()) return out;
    Out o{sarc_read(yaz0_decode(szs)).at("Link.bfres")};
    const size_t g = o.rel(0x24);
    for (uint32_t i = 0; i < o.u32(g + 4); i++) {
        const size_t t = o.entry(g, (int)i);
        std::string name;
        for (size_t q = o.rel(g + 8 + 16 * (i + 1) + 8); o.f[q]; q++) name += (char)o.f[q];
        const Image px = bc_decode(0x31, 16, 16, gx2_untile_level0(0x31, 16, 16, 4, 0, &o.f[o.rel(t + 0xB0)], o.u32(t + 0x24)));
        out[name] = {px.px[0], px.px[1], px.px[2]};
    }
    return out;
}

// HD's own texture's texel as the game has it (flat_hd, BC1)
static std::array<int, 3> hd_texel(uint8_t v) {
    const Image px = bc_decode(0x31, 16, 16, bc_encode(0x31, solid(16, 16, v, v, v)));
    return {px.px[0], px.px[1], px.px[2]};
}

static bool grey_near(const std::array<int, 3>& c, int v, int tol = 6) {
    return std::abs(c[0] - v) <= tol && std::abs(c[1] - v) <= tol && std::abs(c[2] - v) <= tol;
}

static void repainted_textures() {
    // HD's own: all grey 100. The pack: the body's texture as it was (red, well off: replaced as before), a pupil
    // repainted a little (112: further than the game's own, under the survey's margin of 15), the eye shapes'
    // first frame repainted the same, their second frame and an unrelated texture only slightly off (104)
    const std::vector<std::pair<std::string, std::vector<std::string>>> mats = {{"body", {"testtex"}}, {"hat", {"pupil", "eyes.1"}}};
    const Bytes hd = hd_with(mats, {flat_hd("testtex", 100), flat_hd("pupil", 100), flat_hd("eyes.1", 100), flat_hd("eyes.2", 100),
                                    flat_hd("keep", 100)});
    const s::J3DModel m = model_with(flat_tex("testtex", 8, 8, 255, 0, 0), flat_tex("pupil", 8, 8, 112, 112, 112),
                                     {flat_tex("eyes.1", 8, 8, 112, 112, 112), flat_tex("eyes.2", 8, 8, 104, 104, 104),
                                      flat_tex("keep", 8, 8, 104, 104, 104)});
    std::string report;
    auto px = convert_texels(hd, s::rarc({{"cl.bdl", s::j3d(m)}}), report);
    CHECK(px.size() == 5);
    CHECK(px["testtex"][0] > 240 && px["testtex"][1] < 16);
    CHECK(grey_near(px["pupil"], 112));   // the pack's pupil (#783: was HD's)
    CHECK(grey_near(px["eyes.1"], 112));  // the pack's eye shape
    CHECK(grey_near(px["eyes.2"], 104, 4) && px["eyes.2"] != hd_texel(100));  // its other frame along with it
    CHECK(px["keep"] == hd_texel(100));  // close to HD's and in no repainted family: HD's own
    CHECK(report.find("texture pupil") != std::string::npos && report.find("texture eyes.2") != std::string::npos);
    CHECK(report.find("texture keep") == std::string::npos);
    // the same pack with the pictures left as the game's (within 3 of HD's): nothing but the body's texture changes
    const s::J3DModel same = model_with(flat_tex("testtex", 8, 8, 255, 0, 0), flat_tex("pupil", 8, 8, 101, 101, 101),
                                        {flat_tex("eyes.1", 8, 8, 101, 101, 101), flat_tex("eyes.2", 8, 8, 104, 104, 104),
                                         flat_tex("keep", 8, 8, 104, 104, 104)});
    px = convert_texels(hd, s::rarc({{"cl.bdl", s::j3d(same)}}), report);
    for (const char* t : {"pupil", "eyes.1", "eyes.2", "keep"}) CHECK(px[t] == hd_texel(100));
    CHECK(report.find("texture pupil") == std::string::npos && report.find("texture eyes") == std::string::npos);
}

static void casual_layout() {
    // HD's hero and casual body textures (grey 100); the pack paints the hero clothes red on a body laid out anew
    // (16x8: another shape than the original's 8x8)
    const std::vector<std::pair<std::string, std::vector<std::string>>> mats = {{"body", {"linktexS3TC"}}, {"hat", {}}};
    const Bytes hd = hd_with(mats, {flat_hd("linktexS3TC", 100), flat_hd("linktexbci4", 100)});
    const Bytes bdl = s::j3d(model_with(flat_tex("linktexS3TC", 16, 8, 255, 0, 0), flat_tex("unused", 8, 8, 0, 0, 0), {}));
    std::string report;
    // the game's own casual texture (the original's shape, as HD's) left with it: the hero clothes' texture for both
    auto px = convert_texels(hd, s::rarc({{"cl.bdl", bdl}, {"linktexbci4.bti", s::bti(flat_tex("linktexbci4", 8, 8, 100, 100, 100))}}), report);
    CHECK(px["linktexS3TC"][0] > 240 && px["linktexS3TC"][1] < 16);
    CHECK(px["linktexbci4"][0] > 240 && px["linktexbci4"][1] < 16);
    CHECK(report.find("casual clothes:") != std::string::npos);
    // the pack's own casual texture (painted blue) in the original's shape: kept as the pack has it
    px = convert_texels(hd, s::rarc({{"cl.bdl", bdl}, {"linktexbci4.bti", s::bti(flat_tex("linktexbci4", 8, 8, 0, 0, 255))}}), report);
    CHECK(px["linktexbci4"][2] > 240 && px["linktexbci4"][0] < 16);
    CHECK(report.find("casual clothes:") == std::string::npos);
    // the game's colours but in the body's shape (16x8, laid out for this body): kept
    px = convert_texels(hd, s::rarc({{"cl.bdl", bdl}, {"linktexbci4.bti", s::bti(flat_tex("linktexbci4", 16, 8, 100, 100, 100))}}), report);
    CHECK(grey_near(px["linktexbci4"], 100, 3));
    CHECK(report.find("casual clothes:") == std::string::npos);
}

static void refusals() {
    const Scene sc = scene();
    Bytes out;
    // not a player model
    Result r = convert(s::rarc({{"other.bdl", s::j3d(gc_model())}}), sc.pack, out);
    CHECK(r.error.find("no cl.bdl") != std::string::npos);
    r = convert(Bytes(100, 0), sc.pack, out);
    CHECK(!r.error.empty());
    r = convert(sc.arc, s::sarc({{"x", Bytes(3, 1)}}), out);
    CHECK(r.error.find("without Link.szs") != std::string::npos);
    // damaged models: refused ("skipped cl": nothing converted) or converted, never a crash or a read past the data (ASan builds check the latter)
    const Bytes bdl = s::j3d(gc_model());
    std::mt19937 rng(7);
    int errors = 0, done = 0;
    const char* fuzz = getenv("GCMODEL_TEST_FUZZ");  // (more rounds for a sanitizer build)
    const int rounds = fuzz ? atoi(fuzz) : 600;
    for (int it = 0; it < rounds; it++) {
        Bytes b = bdl;
        const int flips = 1 + (int)(rng() % 8);
        for (int k = 0; k < flips; k++) b[rng() % b.size()] = (uint8_t)rng();
        if (it % 5 == 0) b.resize(rng() % b.size());
        r = convert(s::rarc({{"cl.bdl", b}}), sc.pack, out);
        (r.error.empty() && r.report.find("skipped cl") == std::string::npos ? done : errors)++;
    }
    fprintf(stderr, "damaged models: %d refused, %d converted\n", errors, done);
    CHECK(errors > 0);
}

// the live part (mods/player_models_core.h): the converted file put over the game's in a pretend guest memory
static void in_memory() {
    namespace pm = player_models;
    const Scene sc = scene();
    Bytes szs;
    CHECK(convert(sc.arc, sc.pack, szs).error.empty());
    const Bytes model = sarc_read(yaz0_decode(szs)).at("Link.bfres");
    const Bytes game = hd_bfres();
    const pm::Layout gl = pm::layout(game);
    CHECK(gl.buffers.size() == 4 && gl.textures.size() == 1);  // 2 vertex + 2 index buffers
    // guest memory: the game's file at 0x10000000 as the game leaves it after loading (data pointers set)
    const uint32_t base = 0x10000000;
    Bytes low(game.size() + 0x1000, 0), area(pm::kAreaSize, 0);
    memcpy(low.data(), game.data(), game.size());
    for (auto& b : gl.buffers) pm::put_be32(&low[b.at], base + b.data);
    const Bytes loaded = low;
    const pm::Memory mem = [&](uint32_t a) -> uint8_t* {
        if (a >= pm::kArea && a < pm::kArea + pm::kAreaSize) return &area[a - pm::kArea];
        if (a >= base && a < base + low.size()) return &low[a - base];
        fprintf(stderr, "address %08X outside the pretend memory\n", a);
        abort();
    };
    std::string why;
    auto m = pm::make_model("synthetic", game, gl, model, why);
    CHECK(m && why.empty());
    if (!m) return;
    CHECK(!m->runs.empty() && !m->fixes.empty() && !m->probes.empty());
    CHECK(m->tail0 + m->tail.size() == model.size());
    CHECK(pm::holds(mem, base, *m, false) && !pm::holds(mem, base, *m, true));
    CHECK(pm::noted(mem).empty());
    pm::write_in(mem, base, *m);
    CHECK(pm::holds(mem, base, *m, true) && !pm::holds(mem, base, *m, false));
    CHECK(pm::noted(mem) == "synthetic");
    // each changed buffer's data pointer aims into the area, at the model's data
    const pm::Layout ml = pm::layout(model);
    int moved = 0;
    for (size_t i = 0; i < ml.buffers.size(); i++) {
        const uint32_t p = pm::be32(&low[ml.buffers[i].at]);
        if (ml.buffers[i].data == gl.buffers[i].data) {
            CHECK(p == base + gl.buffers[i].data);
            continue;
        }
        moved++;
        CHECK(p >= pm::kArea + pm::kHeader && p + ml.buffers[i].size <= pm::kArea + pm::kAreaSize);
        CHECK(!memcmp(mem(p), &model[ml.buffers[i].data], ml.buffers[i].size));
    }
    CHECK(moved == 4);
    // a relative offset (the vertex buffer's data offset, +0x14) followed from memory lands on the same bytes
    {
        const uint32_t at = ml.buffers[0].at + 0x14;
        const uint32_t to = (uint32_t)((int64_t)base + at + (int32_t)pm::be32(&low[at]));
        CHECK(to >= pm::kArea && !memcmp(mem(to), &model[ml.buffers[0].data], 16));
    }
    // the texture's data replaced in place
    const auto& t = gl.textures[0].second;
    CHECK(!memcmp(&low[t[0]], &model[t[0]], t[1]) && memcmp(&loaded[t[0]], &model[t[0]], t[1]));
    // out again: the memory exactly as the game had it
    pm::write_out(mem, base, *m);
    CHECK(low == loaded);
    CHECK(pm::noted(mem).empty() && pm::holds(mem, base, *m, false));
    // refusals: a file made from another Link, a damaged one
    s::HDModel other;
    other.name = "cl";
    other.bones = {{"root", -1, 0, -1, {0, 0, 0}}};
    s::HDShape sh;
    sh.name = "x", sh.attrs = {{"_p0", 0x811}};
    other.shapes = {sh};
    other.materials = {{"x", {}}};
    CHECK(!pm::make_model("other", game, gl, s::bfres({other}, {}), why) && !why.empty());
    Bytes small(game.begin(), game.begin() + 0x100);
    CHECK(!pm::make_model("small", game, gl, small, why));
    // a new game: no events but the two set from the start
    uint8_t ev[0x100] = {};
    ev[0x7E] = 1, ev[0xBE] = 4;
    CHECK(pm::new_game(ev));
    ev[3] = 1;
    CHECK(!pm::new_game(ev));
}

int main() {
    containers();
    textures();
    j3d_reader();
    convert_scene();
    repainted_textures();
    casual_layout();
    refusals();
    in_memory();
    if (g_fail) {
        fprintf(stderr, "gcmodel_test: %d failed\n", g_fail);
        return 1;
    }
    printf("gcmodel_test: ok\n");
    return 0;
}
