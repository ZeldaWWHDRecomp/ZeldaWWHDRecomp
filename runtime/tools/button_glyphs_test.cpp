// Run the production glyph hooks on synthetic guest objects. No game files or GPU needed.
#include "button_glyphs.h"
#include "button_glyph_art.h"
#include "button_glyph_font.h"
#include "guest_addr.h"
#include "aspect.h"
#include "gx2/gx2_cmd.h"
#include "mods/hud_layout_parts.h"
#include "gfx/stereo.h"
#include "input_map.h"
#include "runtime.h"
#include "shared_patch.h"
#include "test_user_folder.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif

extern "C" {
void hook_0286E9F0(Cpu* c);
void hook_028F7C7C(Cpu* c);
void hook_02874D54(Cpu* c);
void hook_028766CC(Cpu* c);
void site_0287714C(Cpu* c);
void site_02877150(Cpu* c);
}

// The real aspect hook is included in this test; only GPU emission and guest originals are
// stubbed. This verifies composition, rather than substituting a fake aspect callback.
static unsigned missing_caption_logs=0;
void log_msg(const char* fmt, ...) {
    if (std::strstr(fmt,"key captions unavailable")) ++missing_caption_logs;
}
namespace framegen { bool requested() { return false; } }  // 60 fps (generated): off in this test
namespace threads { void block_begin() {} void block_end() {} }
namespace hud_layout { bool marked() { return false; } }  // (no layout marker in this test)
namespace gx2 {
bool recording = false;
std::vector<std::vector<uint32_t>> layoutCommands;
bool recording_display_list() { return recording; }
void emit(Op op, const uint32_t* words, uint32_t count) {
    if (op == OP_LAYOUT_CONTENT) layoutCommands.emplace_back(words, words + count);
}
}
namespace mods::cemu { float aspect_ratio() { return 0; } }
namespace mods { void play_context_pane(uint32_t) {} }  // the context buttons' pane observer (mods/play_context.cpp)
namespace mods { bool play_context_logs_panes() { return false; } }
namespace mods { float hud_fade_alpha_of(uint32_t) { return 1.f; } int hud_pane_hide(uint32_t) { return 0; } }  // HUD fades (mods/hud_fade.cpp)
// the player's own HUD layout (mods/hud_fade.cpp): never changed in this test
namespace mods { hudparts::Place hud_part_place(int) { return {}; } bool hud_parts_used() { return false; } int hud_part_of(uint32_t) { return -1; } bool one_screen_off_tv() { return false; } }
namespace gx2 { uint32_t* regs() { static uint32_t none[0xB000]; return none; } }
namespace mods::coop { void particle(Cpu*) {} namespace sync { bool hud_hidden() { return false; } } }  // online co-op (mods/coop_*.cpp)
namespace mods { bool g_test_item_names = false; bool item_names_on_hud() { return g_test_item_names; } }  // the item ring's names (mods/item_ring.cpp)
extern "C" void f_025A847C_orig(Cpu*) {}
extern "C" void f_02704D2C_orig(Cpu*) {}
extern "C" void f_0282D9C0_orig(Cpu*) {}
extern "C" void f_02874038_orig(Cpu*) {}
extern "C" void f_02877100_orig(Cpu*) {}
extern "C" void f_028F8250_orig(Cpu*) {}
extern "C" void f_026F8CD0_orig(Cpu*) {}
extern "C" void f_02001924_orig(Cpu*) {}
extern "C" void f_0265C790_orig(Cpu*) {}
extern "C" void f_0267FFDC_orig(Cpu*) {}
extern "C" void f_026BC634_orig(Cpu*) {}

namespace {
constexpr uint32_t base = 0x15000000, writer = base, list = base + 0x100, picture = base + 0x1000, text_box = base + 0x2000;
constexpr uint32_t first_quad = list + 0xA4;
constexpr uint32_t kArena = 0x4000000;  // synthetic guest memory, including the expanded composed atlas
constexpr std::array<uint32_t, 2> authored = {0xFFFFFFFF, 0xB0804042};
constexpr std::array<uint32_t, 2> shoulder_word_ink = {0x3B91E5FF,0x174B8042};
constexpr std::array<uint32_t, 4> corners = {0xFFFFFFFF, 0x80A0C042, 0x00000000, 0xFFFFFF80};
uint32_t printed_character;
uint32_t allocated_bytes=0;
unsigned diagram_invalidates=0, diagram_drains=0;
bool expect_keyboard_fallback=false, missing_keyboard_glyph=false;
int expected_plain = -1;
int expected_action = -1;
bool expect_xbox;      // Xbox positions (the HUD cluster moves)
bool expect_tint;      // Xbox colours on face icons and pictures
bool expect_gc_palette;  // ... in the GameCube palette (Face button colours: GameCube, #584)
bool expect_gamecube_picture_texture;
uint32_t gamecube_material = base + 0xB000;
uint32_t stock_picture_texture = base + 0xB100;
int expect_names = 0;  // shoulder labels: 0 stock, 1 L1/R1/L2/R2, 2 LB/RB/LT/RT
int expect_shapes = -1;  // PlayStation shapes: -1 none, 0 without colours, 1 coloured
bool hud_letter = false;  // the text box under test is a HUD face letter (T_A_00 on P_A_00)
bool expect_ring = false;  // ... and the GameCube cluster's A with its ring
bool expect_star = false;  // ... the GameCube parry A's star
std::array<int, 4> expected_buttons = {0, 1, 2, 3};
std::array<int, 4> expected_spots = {0, 1, 2, 3};  // where each face's HUD group is drawn
std::array<float, 4> drawn_quad{};  // the first quad's size and position as vertex generation saw it
uint32_t drawn_sheet = 0;
uint8_t drawn_flags = 0;  // the first quad's +0x2F as vertex generation saw it (bit 0: coverage glyph)
uint32_t drawn_ink = 0;
// Mirror the production style from the live mapping (input_map::prompt_style, tested on its own
// in input_map_test); the hooks must draw exactly that.
void expect_current() {
    const auto look = input_map::active_prompt_style();
    expected_buttons = look.buttons;
    expected_spots = look.spots;
    expect_xbox = look.positions;
    expect_tint = look.face == input_map::FaceStyle::kXbox && look.colours;
    expect_gc_palette = look.gamecube_colours;
    expect_names = (int)look.shoulders;
    expect_shapes = look.face == input_map::FaceStyle::kPlayStation ? (look.colours ? 1 : 0)
                  : look.face == input_map::FaceStyle::kGameCube ? 2 : -1;
}
int picture_face;
unsigned prints = 0, text_draws = 0;
std::atomic<unsigned> picture_draws{0};  // also drawn from two threads (concurrent_draw_test)
std::atomic<bool> yield_in_draw{false};  // let the other thread run while a picture is drawn
bool reenter_build = false;  // each text build first runs a second one of the same text inside it
bool inside_build = false;
// The composed atlases (sheet info objects): the GameCube look's, with its rows, and the other looks'.
// `atlas` reads as the one the current look draws with.
struct LiveAtlas {
    uint32_t plain = 0, gamecube = 0;
    operator uint32_t() const {
        return input_map::active_prompt_style().face == input_map::FaceStyle::kGameCube ? gamecube : plain;
    }
} atlas;
bool expect_frame = true;
bool font_available = true;
float label_centre = 0;
std::array<uint32_t,button_glyphs::kAtlasGlyphs> font_records{};
unsigned font_queries = 0;
std::vector<uint32_t> keycap_sheets;
float keycap_u=0, keycap_v=0;
void layout(input_map::FaceLayout choice);

#ifndef _WIN32
void* map_guest_region(uint32_t address, size_t size) {
    int flags = MAP_PRIVATE | MAP_ANONYMOUS;
#ifdef MAP_FIXED_NOREPLACE
    flags |= MAP_FIXED_NOREPLACE;
#endif
    void* p = mmap(mem::ptr(address), size, PROT_READ | PROT_WRITE, flags, -1, 0);
    if (p != MAP_FAILED && p != mem::ptr(address)) { munmap(p, size); return MAP_FAILED; }
    return p;
}
#endif

constexpr uint32_t cluster = base + 0x3000;
constexpr std::array<uint32_t, 5> groups = {base + 0x3200, base + 0x3600, base + 0x3800,
                                         base + 0x3A00, base + 0x3400};  // A/B/X/Y/special A
constexpr std::array<uint32_t, 4> face_panes = {base + 0x3C00, groups[1], base + 0x4000, base + 0x4200};
constexpr uint32_t special_a = base + 0x3E00, item_x = base + 0x4600, trigger = base + 0x4800, trigger_word = base + 0x4400;

struct Point { float x, y; };

Point position(uint32_t pane) { return {(float)ldf32(pane + 0x54), (float)ldf32(pane + 0x64)}; }
void same_point(Point actual, Point expected) {
    assert(std::fabs(actual.x - expected.x) < 0.001f);
    assert(std::fabs(actual.y - expected.y) < 0.001f);
}

void pane(uint32_t address, const char* name, float x, float y) {
    std::memset(mem::ptr(address), 0, 0x100);
    std::strcpy((char*)mem::ptr(address + 0x80), name);
    st32(address + 0x14, address + 0x14);
    st32(address + 0x18, address + 0x14);
    stf32(address + 0x1C, x);
    stf32(address + 0x20, y);
    stf32(address + 0x34, 1);
    stf32(address + 0x38, 1);
}

void child(uint32_t parent, uint32_t node) {
    const uint32_t tail = ld32(parent + 0x18);
    st32(node, parent + 0x14);
    st32(node + 4, tail);
    st32(tail, node);
    st32(parent + 0x18, node);
    st32(node + 0x0C, parent);
}

// Model Pane::CalculateMtx's cached matrices, parent-dirty propagation and recursive child
// calls. All face placement runs through the production wrapper used by the aspect hook.
void matrix(Cpu* c) {
    const uint32_t address = c->r[3], parent = ld32(address + 0x0C);
    const bool dirty = c->r[5] || (ld8(address + 0x44) & 0x10);
    if (dirty) {
        const float angle = (float)ldf32(address + 0x30) * 0.01745329252f;
        const float sx = (float)ldf32(address + 0x34), sy = (float)ldf32(address + 0x38);
        const float x = (float)ldf32(address + 0x1C), y = (float)ldf32(address + 0x20);
        const float a = std::cos(angle) * sx, b = -std::sin(angle) * sy;
        const float d = std::sin(angle) * sx, e = std::cos(angle) * sy;
        const float pa = parent ? (float)ldf32(parent + 0x48) : 1;
        const float pb = parent ? (float)ldf32(parent + 0x4C) : 0;
        const float pd = parent ? (float)ldf32(parent + 0x58) : 0;
        const float pe = parent ? (float)ldf32(parent + 0x5C) : 1;
        const Point origin = parent ? position(parent) : Point{0, 0};
        stf32(address + 0x48, pa*a + pb*d);
        stf32(address + 0x4C, pa*b + pb*e);
        stf32(address + 0x58, pd*a + pe*d);
        stf32(address + 0x5C, pd*b + pe*e);
        stf32(address + 0x54, origin.x + pa*x + pb*y);
        stf32(address + 0x64, origin.y + pd*x + pe*y);
        st8(address + 0x44, ld8(address + 0x44) & ~0x10);
    }
    const uint32_t sentinel = address + 0x14;
    for (uint32_t node = ld32(sentinel); node != sentinel; node = ld32(node)) {
        Cpu next{};
        next.r[3] = node;
        next.r[5] = dirty;
        hook_028766CC(&next);
    }
    c->r[3] = 0xC004;
}

void calculate(bool dirty) {
    Cpu c{};
    c.r[3] = cluster;
    c.r[5] = dirty;
    hook_028766CC(&c);
    assert(c.r[3] == 0xC004);
}

// Actual CommandGuide hierarchy/authoring coordinates, including different nested parents.
void build_cluster() {
    pane(cluster, "N_All_00", 509, 238);
    pane(groups[0], "W_SetSeatA_00", 40, -35);
    pane(groups[1], "P_B_00", -9, -86);
    pane(groups[2], "N_X_00", 10, -1);
    pane(groups[3], "N_Y_00", 10, -1);
    pane(groups[4], "P_SetSeatASpecial_00", 40, -35);
    for (auto node : groups) child(cluster, node);
    pane(face_panes[0], "P_A_00", 0, -1.19055f); child(groups[0], face_panes[0]);
    stf32(face_panes[0] + 0x3C, 64); stf32(face_panes[0] + 0x40, 64);
    pane(face_panes[2], "P_X_00", -19, 14); child(groups[2], face_panes[2]);
    pane(face_panes[3], "P_Y_00", -67, -35); child(groups[3], face_panes[3]);
    pane(special_a, "P_ASpecial_00", 0, -1.5f); child(groups[4], special_a);
    pane(item_x, "L_XItemIcon_00", -2, 12); child(face_panes[2], item_x);
    pane(trigger, "P_ZR_00", 66, 96); child(cluster, trigger);
    pane(trigger_word, "T_CommandZR_00", -60, 0); child(trigger, trigger_word);
    // Current aspect anchoring recognises world-positioned roots by their floating prompt.
    pane(base + 0x4A00, "L_CommandA_00", 0, -247); child(cluster, base + 0x4A00);
}

// Never restyled: both guides, a lone face included, run the stock matrix pass. A local move
// without the game's dirty flag stays out of the cached matrices, so no refresh is forced.
void stock_guide_test() {
    aspect::set_mode(aspect::kOriginal);
    aspect::on_swap();
    build_cluster();
    calculate(true);
    std::array<Point, 4> drawn;
    for (int i = 0; i < 4; ++i) drawn[i] = position(face_panes[i]);
    const uint32_t guide = base + 0xA000;
    const double x = ldf32(groups[1] + 0x1C);
    stf32(groups[1] + 0x1C, x + 5);
    for (uint32_t vtable : {0x100EE5F8u, 0x100EE378u})
        for (uint8_t buttons : {1, 2, 4, 8, 3, 0x1F}) {
            st32(guide + 4, vtable); st8(guide + 0xDD, buttons);
            Cpu c{}; c.r[3] = guide;
            button_glyphs::calculate_parts(&c, [](Cpu*) { calculate(false); });
            for (int i = 0; i < 4; ++i) same_point(position(face_panes[i]), drawn[i]);
        }
    stf32(groups[1] + 0x1C, x);
    std::memset(mem::ptr(guide), 0, 0x100);
}

void positions_test() {
    aspect::set_mode(aspect::kOriginal);
    aspect::on_swap();
    build_cluster();

    const std::array<uint32_t, 12> nodes = {cluster, groups[0], groups[1], groups[2], groups[3], groups[4],
        face_panes[0], face_panes[2], face_panes[3], special_a, item_x, trigger};
    std::array<std::array<uint32_t, 8>, nodes.size()> authored_positions;
    for (uint32_t i = 0; i < nodes.size(); i++)
        for (uint32_t j = 0; j < 8; j++) authored_positions[i][j] = ld32(nodes[i] + 0x1C + 4*j);

    layout(input_map::FaceLayout::kPosition);
    calculate(true);
    std::array<Point, 4> original;
    for (uint32_t i = 0; i < 4; i++) original[i] = position(face_panes[i]);
    const Point original_special = position(special_a), original_item = position(item_x), original_trigger = position(trigger);
    // Nintendo's A is east, B south, X north, Y west. Xbox transposes each pair's positions.
    assert(original[0].x > original[1].x && original[0].y > original[1].y);
    assert(original[2].y > original[3].y && original[2].x > original[3].x);
    // -1: by-position defaults with a shuffled face set (Xbox A does A, X sword, Y item X,
    // B item Y), so each group takes its own pad button's spot, not by label's pairwise swap
    for (int mode : {int(input_map::FaceLayout::kLabels), int(input_map::FaceLayout::kLabels),
                     int(input_map::FaceLayout::kPosition), int(input_map::FaceLayout::kLabels),
                     int(input_map::FaceLayout::kCustom), -1, int(input_map::FaceLayout::kPosition)}) {
        if (mode >= 0) layout(input_map::FaceLayout(mode));
        else {
            auto mapping = input_map::Mapping::defaults();
            mapping.pad[input_map::kA] = input_map::kPadA;
            mapping.pad[input_map::kB] = input_map::kPadX;
            mapping.pad[input_map::kX] = input_map::kPadY;
            mapping.pad[input_map::kY] = input_map::kPadB;
            mapping.prompts = input_map::Mapping::Prompts::kXbox;
            input_map::set_current(mapping, false);
            expect_current();
            assert(!expect_xbox && (expected_spots == std::array<int, 4>{1, 3, 2, 0}));
        }
        calculate(false);  // cached matrices must update without an external dirty flag
        for (uint32_t i = 0; i < 4; i++) {
            const Point expected = original[expected_spots[i]];
            if (i == 0 && std::fabs(position(face_panes[i]).y - expected.y) > 0.001f)
                std::fprintf(stderr, "A is not at its spot: y=%g, expected=%g\n", position(face_panes[i]).y, expected.y);
            same_point(position(face_panes[i]), expected);
        }
        const Point a_delta{original[expected_spots[0]].x - original[0].x, original[expected_spots[0]].y - original[0].y};
        const Point x_delta{original[expected_spots[2]].x - original[2].x, original[expected_spots[2]].y - original[2].y};
        same_point(position(special_a), {original_special.x + a_delta.x, original_special.y + a_delta.y});
        same_point(position(item_x), {original_item.x + x_delta.x, original_item.y + x_delta.y});
        same_point(position(trigger), original_trigger);
        for (uint32_t i = 0; i < nodes.size(); i++)
            for (uint32_t j = 0; j < 8; j++) assert(ld32(nodes[i] + 0x1C + 4*j) == authored_positions[i][j]);
    }

    auto mapping = input_map::Mapping::defaults();
    mapping.prompts = input_map::Mapping::Prompts::kGameCube;
    input_map::set_current(mapping, false); expect_current();
    calculate(false);
    std::array<Point,4> arranged;
    for (int i = 0; i < 4; ++i) arranged[i]=position(face_panes[i]);
    assert(arranged[1].x < arranged[0].x && arranged[1].y < arranged[0].y); // B down-left
    assert(arranged[2].x > arranged[0].x);                                  // X right
    assert(arranged[3].y > arranged[0].y);                                  // Y above
    // spaced in A disc radii (the A picture's size), as on the GameCube
    const float r = 64 * button_glyphs::kGameCubeADisc;
    same_point(arranged[1], {arranged[0].x - 1.562f*r, arranged[0].y - 1.164f*r});
    same_point(arranged[2], {arranged[0].x + 1.969f*r, arranged[0].y - 0.127f*r});
    same_point(arranged[3], {arranged[0].x - 0.150f*r, arranged[0].y + 1.960f*r});
    // the ZR plate (the GameCube's R) up and right beyond Z
    same_point(position(trigger), {arranged[0].x + 2.737f*r, arranged[0].y + 3.483f*r});
    // its word over the plate's left half
    same_point(position(trigger_word), {position(trigger).x + 0.04f*r, position(trigger).y - 0.17f*r});
    // The special A and item art move with their face groups.
    same_point(position(special_a), original_special);
    const Point moved_item=position(item_x);
    same_point({moved_item.x-original_item.x,moved_item.y-original_item.y},
               {arranged[2].x-original[2].x,arranged[2].y-original[2].y});
    layout(input_map::FaceLayout::kPosition);

    // Every OK/Back pair, in either order, stays in the menu's original two-row area.
    const uint32_t guide = base + 0x6400;
    st32(guide + 4, 0x100EE5F8); st8(guide + 0xDD, 3);
    auto calculate_guide = [&] {
        Cpu c{}; c.r[3] = guide;
        button_glyphs::calculate_parts(&c, [](Cpu*) { calculate(false); });
    };
    const Point right = original[0], bottom = original[1], top = original[2], left = original[3];
    const float right_shift = right.x - bottom.x;
    struct Pair { int a, b; Point first, second; };
    const Pair pairs[] = {
        {0, 1, bottom, right},
        {0, 2, {right.x, bottom.y}, {left.x + right_shift, left.y}},
        {0, 3, {right.x, bottom.y}, {top.x + right_shift, right.y + (top.y - right.y) / 3.0f}},
        {1, 2, {right.x, bottom.y}, {left.x, bottom.y}},
        {1, 3, {right.x, bottom.y}, {top.x, right.y}},
        {2, 3, {left.x + right_shift, bottom.y}, {top.x + right_shift, right.y}},
    };
    for (const auto& pair : pairs) for (bool reverse : {false, true}) {
        auto mapping = input_map::Mapping::defaults();
        mapping.prompts = input_map::Mapping::Prompts::kXbox;
        mapping.pad[input_map::kA] = input_map::kPadA + (reverse ? pair.b : pair.a);
        mapping.pad[input_map::kB] = input_map::kPadA + (reverse ? pair.a : pair.b);
        int item = input_map::kX;
        for (int i = 0; i < 4; i++) if (i != pair.a && i != pair.b) mapping.pad[item++] = input_map::kPadA + i;
        input_map::set_current(mapping, false); expect_current();
        // The pair holds on every frame while the guide's retained buttons stay A and B, which
        // includes its exit animation after the scene has returned to gameplay.
        for (int frame = 0; frame < 3; ++frame) {
            calculate_guide();
            same_point(position(face_panes[0]), reverse ? pair.second : pair.first);
            same_point(position(face_panes[1]), reverse ? pair.first : pair.second);
            for (int i = 2; i < 4; i++) same_point(position(face_panes[i]), original[expected_spots[i]]);
            for (uint32_t i = 0; i < nodes.size(); i++)
                for (uint32_t j = 0; j < 8; j++) assert(ld32(nodes[i] + 0x1C + 4*j) == authored_positions[i][j]);
        }
        // A different layout in the same frame must not inherit the compact placement.
        calculate(false);
        for (int i = 0; i < 4; i++) same_point(position(face_panes[i]), original[expected_spots[i]]);
        for (uint32_t vtable : {0x100EE5F8u, 0x100EE378u}) {
            st32(guide + 4, vtable);
            st8(guide + 0xDD, vtable == 0x100EE5F8 ? 0x1F : 3);
            calculate_guide();
            for (int i = 0; i < 4; i++) same_point(position(face_panes[i]), original[expected_spots[i]]);
        }
        st32(guide + 4, 0x100EE5F8); st8(guide + 0xDD, 3);
    }
    // A lone face stays where the game draws it in both guides, for all bindings and icon styles.
    for (auto prompts : {input_map::Mapping::Prompts::kOriginal, input_map::Mapping::Prompts::kXbox,
                         input_map::Mapping::Prompts::kPlayStation}) {
        std::array<int, 4> buttons{0, 1, 2, 3};
        do {
            auto mapping = input_map::Mapping::defaults();
            mapping.prompts = prompts;
            for (int i = 0; i < 4; ++i) mapping.pad[input_map::kA + i] = input_map::kPadA + buttons[i];
            input_map::set_current(mapping, false); expect_current();
            for (uint32_t vtable : {0x100EE5F8u, 0x100EE378u}) {
                st32(guide + 4, vtable);
                for (int face = 0; face < 4; ++face) {
                    st8(guide + 0xDD, 1u << face);
                    calculate_guide();
                    same_point(position(face_panes[face]), original[face]);
                    // true N logic redoes the frame's matrices outside calcLayout on its earlier steps: the lone
                    // face stays put there too (#1019: it jumped to its binding's spot on those steps)
                    button_glyphs::set_replaying_layouts(true);
                    calculate(false);
                    button_glyphs::set_replaying_layouts(false);
                    same_point(position(face_panes[face]), original[face]);
                    for (uint32_t i = 0; i < nodes.size(); ++i)
                        for (uint32_t j = 0; j < 8; ++j)
                            assert(ld32(nodes[i] + 0x1C + 4*j) == authored_positions[i][j]);
                    // Hidden, full, and face-plus-shoulder guides restore the regular spread.
                    for (uint8_t mask : {0, 0x1F, 0x3F, 0x11, 0x21}) {
                        st8(guide + 0xDD, mask);
                        calculate_guide();
                        for (int i = 0; i < 4; ++i)
                            same_point(position(face_panes[i]), original[expected_spots[i]]);
                    }
                }
            }
            // Unrelated layouts cannot inherit the previous guide's single-button placement.
            st32(guide + 4, 0); st8(guide + 0xDD, 1);
            calculate_guide();
            for (int i = 0; i < 4; ++i) same_point(position(face_panes[i]), original[expected_spots[i]]);
        } while (std::next_permutation(buttons.begin(), buttons.end()));
    }

    // Different viewport origin/scale, and animated container scale/rotation: compare the
    // actual centres in common-parent space, not hard-coded screen offsets or cached globals.
    stf32(cluster + 0x1C, 700);
    stf32(cluster + 0x34, 1.5f);
    stf32(cluster + 0x38, 0.75f);
    stf32(groups[0] + 0x34, 1.2f);
    stf32(groups[2] + 0x38, 1.25f);
    stf32(groups[3] + 0x30, 12);
    aspect::layout_root_target(cluster, true);
    aspect::set_mode(aspect::k21x9);
    aspect::on_swap();
    layout(input_map::FaceLayout::kPosition);
    calculate(true);
    std::array<Point, 4> animated;
    for (uint32_t i = 0; i < 4; i++) animated[i] = position(face_panes[i]);
    layout(input_map::FaceLayout::kLabels);
    calculate(false);
    for (uint32_t i = 0; i < 4; i++) same_point(position(face_panes[i]), animated[i ^ 1]);
    // Save states can restore old cached positions: recompute the recognised groups even
    // without a new input generation or an externally dirty matrix.
    for (uint32_t i = 0; i < 4; i++) {
        stf32(face_panes[i] + 0x54, animated[i].x);
        stf32(face_panes[i] + 0x64, animated[i].y);
    }
    calculate(false);
    for (uint32_t i = 0; i < 4; i++) same_point(position(face_panes[i]), animated[i ^ 1]);
    layout(input_map::FaceLayout::kPosition);
    calculate(false);
    for (uint32_t i = 0; i < 4; i++) same_point(position(face_panes[i]), animated[i]);

    // A similarly named but incomplete cluster must not move a standalone prompt or a
    // partial/modded layout. This also excludes the item-assignment screen's linear row.
    std::strcpy((char*)mem::ptr(groups[3] + 0x80), "N_Unrelated_00");
    layout(input_map::FaceLayout::kLabels);
    calculate(true);
    for (uint32_t i = 0; i < 4; i++) same_point(position(face_panes[i]), animated[i]);
    std::strcpy((char*)mem::ptr(groups[3] + 0x80), "N_Y_00");
    std::strcpy((char*)mem::ptr(cluster + 0x80), "N_Other_00");
    calculate(true);
    for (uint32_t i = 0; i < 4; i++) same_point(position(face_panes[i]), animated[i]);

    // A layout reported on the TV and the GamePad in the same frame stays a TV layout (title
    // menus, screen wipes: aspect.cpp RootSeen), so its placement is unchanged...
    std::strcpy((char*)mem::ptr(cluster + 0x80), "N_All_00");
    aspect::layout_root_target(cluster, true);
    aspect::layout_root_target(cluster, false);
    layout(input_map::FaceLayout::kPosition);
    calculate(false);
    for (uint32_t i = 0; i < 4; i++) same_point(position(face_panes[i]), animated[i]);
    // ... while one that moved to the GamePad (drawn only there from the next frame on) loses
    // the TV anchoring within 4 frames and keeps GamePad placement from then on. The game
    // switches a root's screen only behind the Off-TV Play transition's black frames, so the
    // grace frames are never seen. The production aspect hook still composes correctly with a
    // live Xbox placement switch there.
    int moved_at = 0;
    for (int frame = 1; frame <= 8; frame++) {
        aspect::on_swap();
        aspect::layout_root_target(cluster, false);
        calculate(false);
        const bool moved = std::fabs(position(face_panes[0]).x - animated[0].x) > 1;
        if (moved && !moved_at) moved_at = frame;
        assert(moved == (moved_at != 0));  // no flip back to the TV placement
    }
    assert(moved_at >= 1 && moved_at <= 4);  // 4 with the 3-frame grace window
    std::array<Point, 4> gamepad;
    for (uint32_t i = 0; i < 4; i++) gamepad[i] = position(face_panes[i]);
    assert(std::fabs(gamepad[0].x - animated[0].x) > 1);
    layout(input_map::FaceLayout::kLabels);
    calculate(false);
    for (uint32_t i = 0; i < 4; i++) same_point(position(face_panes[i]), gamepad[i ^ 1]);
    aspect::set_mode(aspect::kOriginal);
    aspect::on_swap();
}

// Draw order of the CommandGuide cluster (button_glyphs::draw_pane): a stand-in for Pane::Draw
// draws the pane, then each child through Pane::Draw again, which in the game is the hooked entry
// (aspect.cpp), so every child passes draw_pane too.
std::vector<std::string> drawn_panes;
int plate_frame = -1;  // the ZR plate's own frame as drawn (+0x46, 0 hidden)
void draw_tree(Cpu* c) {
    assert(c->r[4] == 0x1234);  // the DrawInfo, passed through unchanged (also to the held-back words)
    drawn_panes.push_back((const char*)mem::ptr(c->r[3] + 0x80));
    if (drawn_panes.back() == "P_ZR_00") plate_frame = ld8(c->r[3] + 0x46);
    const uint32_t sentinel = c->r[3] + 0x14;
    for (uint32_t node = ld32(sentinel); node != sentinel; node = ld32(node)) {
        Cpu child = *c;
        child.r[3] = node;
        button_glyphs::draw_pane(&child, draw_tree);
    }
}
long at(const char* name) { return std::find(drawn_panes.begin(), drawn_panes.end(), name) - drawn_panes.begin(); }

void draw_order_test() {
    constexpr uint32_t root = base + 0x6000;
    const std::array<uint32_t, 4> group = {base + 0x6200, base + 0x6400, base + 0x6600, base + 0x6800};
    const std::array<uint32_t, 4> button = {base + 0x6A00, base + 0x6C00, base + 0x6E00, base + 0x7000};
    const std::array<uint32_t, 4> word = {base + 0x7200, base + 0x7400, base + 0x7600, base + 0x7800};
    pane(root, "N_All_00", 509, 238);
    const char* groups[] = {"W_SetSeatA_00", "P_B_00", "N_X_00", "N_Y_00"};
    const char* buttons[] = {"P_A_00", "P_B_00", "P_X_00", "P_Y_00"};
    const char* words[] = {"T_CommandA_00", "T_CommandB_00", "T_CommandX_00", "T_CommandY_00"};
    for (int i = 0; i < 4; i++) {
        pane(group[i], groups[i], 0, 0);
        child(root, group[i]);
        uint32_t picture = group[i];  // B's group is its picture
        if (i != 1) {
            pane(button[i], buttons[i], 0, 0);
            child(group[i], button[i]);
            picture = button[i];
        }
        pane(word[i], words[i], 0, 0);
        child(picture, word[i]);
    }
    auto run = [&] {
        drawn_panes.clear();
        Cpu c{};
        c.r[3] = root;
        c.r[4] = 0x1234;
        button_glyphs::draw_pane(&c, draw_tree);
        assert(c.r[3] == root);
        for (const char* w : words) assert(at(w) < (long)drawn_panes.size());  // each word drawn exactly once
        assert(drawn_panes.size() == 4 + 3 + 4 + 1);
    };
    // a restyled look: every word after every button, in the game's order among themselves
    layout(input_map::FaceLayout::kLabels);
    run();
    for (const char* w : words)
        for (const char* b : buttons) assert(at(w) > at(b));
    assert(at("T_CommandA_00") < at("T_CommandB_00") && at("T_CommandX_00") < at("T_CommandY_00"));
    // the original look: the game's order, each word with its own button
    auto mapping = input_map::Mapping::defaults();
    mapping.prompts = input_map::Mapping::Prompts::kOriginal;
    input_map::set_current(mapping, false);
    run();
    assert(at("T_CommandA_00") < at("P_B_00") && at("T_CommandB_00") < at("P_X_00"));
    // another layout root with the same name but not the four groups is drawn as it is
    layout(input_map::FaceLayout::kLabels);
    std::strcpy((char*)mem::ptr(group[3] + 0x80), "N_Other_00");
    run();
    assert(at("T_CommandA_00") < at("P_B_00"));
    std::strcpy((char*)mem::ptr(group[3] + 0x80), "N_Y_00");
    // GameCube: A's group first, whatever its place in the tree, then the other groups over its
    // ring in the game's order, then every word
    pane(root, "N_All_00", 509, 238);
    for (int i : {3, 1, 2, 0}) child(root, group[i]);
    auto gamecube = input_map::Mapping::defaults();
    gamecube.prompts = input_map::Mapping::Prompts::kGameCube;
    input_map::set_current(gamecube, false);
    run();
    assert(at("W_SetSeatA_00") < at("N_Y_00") && at("P_A_00") < at("N_Y_00"));
    assert(at("N_Y_00") < at("P_B_00") && at("P_B_00") < at("N_X_00"));
    for (const char* w : words)
        for (const char* b : buttons) assert(at(w) > at(b));
    layout(input_map::FaceLayout::kLabels);
}

void layout(input_map::FaceLayout choice) {
    auto mapping = input_map::Mapping::defaults();
    input_map::apply_face_layout(mapping, choice);
    if (choice == input_map::FaceLayout::kCustom) mapping.pad[input_map::kX] = input_map::kPadLB;
    input_map::set_current(mapping, false);
    expect_current();
    assert(expect_xbox == (choice == input_map::FaceLayout::kLabels));
}

void print(uint32_t code) {
    Cpu c{};
    c.r[3] = writer;
    c.r[4] = code;
    printed_character = code;
    hook_0286E9F0(&c);
    assert(c.r[3] == 0xC001);  // preserve the original function's return value
}

void draw() {
    // The real TextBox::DrawSelf branches past vertex generation when list+6 is nonzero.
    // Exercise that gate, rather than calling the vertex generator unconditionally.
    button_glyphs::prepare_text_box(text_box);
    if (ld8(list + 6)) return;
    Cpu c{};
    c.r[4] = list;
    c.r[5] = base + 0x1800;  // an optional outline style; never recoloured
    st32(c.r[5], 0x121212A0);
    hook_028F7C7C(&c);
    assert(c.r[3] == 0xC002);
    assert(ld32(c.r[5]) == 0x121212A0);
}

void gamecube_start_test() {
    auto mapping = input_map::Mapping::defaults();
    mapping.prompts = input_map::Mapping::Prompts::kGameCube;
    input_map::set_current(mapping, false);
    expect_current();
    st32(writer + 0x2C, list);
    st32(text_box + 0xFC, list);
    st32(list, 8); st16(list + 4, 0); st8(list + 6, 0);
    print('+');
    assert(button_glyphs::marked_start(ld8(first_quad + 0x2F)));
    draw();  // the draw stub checks the composed atlas row and UVs for the Start button

    mapping.prompts = input_map::Mapping::Prompts::kOriginal;
    input_map::set_current(mapping, false);
    expect_current();
    st16(list + 4, 0); st8(list + 6, 0);
    print('+');
    assert(!button_glyphs::marked_start(ld8(first_quad + 0x2F)));
}

// The parry prompt's A in message text (U+E0A8, HD's green star): the GameCube look's star badge; any
// other look but the keyboard's leaves the game's glyph.
void gamecube_parry_text_test() {
    using P = input_map::Mapping::Prompts;
    for (auto prompts : {P::kGameCube, P::kXbox, P::kOriginal}) {
        auto mapping = input_map::Mapping::defaults();
        mapping.prompts = prompts;
        input_map::set_current(mapping, false);
        expect_current();
        st32(writer + 0x2C, list); st32(text_box + 0xFC, list);
        st32(list, 8); st16(list + 4, 0); st8(list + 6, 0);
        print(0xE0A8);
        assert((button_glyphs::marked_input(ld8(first_quad + 0x2F)) == button_glyphs::kParryInput) == (prompts == P::kGameCube));
        draw();
        assert(drawn_sheet == (prompts == P::kGameCube ? atlas : base + 0xD000));
    }
}

void unchanged_quads(const std::array<uint8_t, 7 * 0x30>& stock) {
    for (uint32_t i = 0; i < stock.size(); i++) {
        const uint8_t want = stock[i];
        const uint8_t actual = ld8(first_quad + i);
        if (i % 0x30 == 0x2F && button_glyphs::marked_face(want) >= 0)
            assert((actual & ~8u) == want);  // only the recorded rendered-style bit may change
        else assert(actual == want);
    }
}

void shoulders_test() {
    st32(writer + 0x2C, list);
    st32(text_box + 0xFC, list);
    st32(list, 8); st16(list + 4, 0); st8(list + 6, 0);
    layout(input_map::FaceLayout::kPosition);
    for (uint32_t i = 0; i < 4; i++) print(0xE083 + i);
    for (uint32_t i = 0; i < 4; i++)
        assert(button_glyphs::marked_shoulder(ld8(first_quad + i*0x30 + 0x2F)) == int(i));
    std::array<uint8_t, 4*0x30> original;
    std::memcpy(original.data(), mem::ptr(first_quad), original.size());
    for (auto mode : {input_map::FaceLayout::kPosition, input_map::FaceLayout::kLabels,
                     input_map::FaceLayout::kLabels, input_map::FaceLayout::kCustom}) {
        layout(mode);
        draw();
        for (uint32_t i = 0; i < original.size(); i++) {
            const uint8_t value = ld8(first_quad + i);
            assert(i % 0x30 == 0x2F ? (value & ~8u) == original[i] : value == original[i]);
        }
    }
    assert(atlas);
    const uint32_t image = ld32(atlas + 0x10 + 0x24);
    // Lettering comes from the queried font masks, including partial edge coverage. Changing
    // those masks changes the composed result: no hard-coded lettering or fallback bitmap.
    // every glyph queried once per composed atlas (the GameCube look's has its own)
    assert(font_queries && font_queries % button_glyphs::kAtlasGlyphs == 0);
    const auto composed = button_glyphs::button_atlas(font_records);
    assert(composed.size() == button_glyphs::kAtlasWidth*button_glyphs::kAtlasHeight*4);
    // The GameCube rows have larger cells; the rows every look shares keep one texel to the art's unit.
    for (int row = 0; row < button_glyphs::kAtlasRows; ++row) for (bool frame : {true, false}) {
        const auto cell = button_glyphs::atlas_cell(row, frame);
        const float size = row < 20 ? 64.f : 128.f;
        assert(std::fabs((cell.u1-cell.u0)*button_glyphs::kAtlasWidth-size) < 0.01f &&
               std::fabs((cell.v1-cell.v0)*button_glyphs::kAtlasHeight-size) < 0.01f &&
               std::fabs(cell.v0*button_glyphs::kAtlasHeight-button_glyphs::atlas_row_top(row)) < 0.01f);
    }
    // Other looks compose the same atlas without the GameCube rows (20-31), which stay empty.
    {
        const auto plain = button_glyphs::button_atlas(font_records, false);
        const size_t split = size_t(button_glyphs::atlas_row_top(20)) * button_glyphs::kAtlasWidth * 4;
        assert(plain.size() == composed.size() && !std::memcmp(plain.data(), composed.data(), split));
        assert(std::all_of(plain.begin() + split, plain.end(), [](uint8_t v) { return v == 0; }));
    }
    // A font without one of the GameCube's own letters (X Y Z S) keeps the atlas for every look: the
    // GameCube cells draw a stroke letter there, the other rows are unchanged.
    for (int missing = 8; missing < button_glyphs::kAtlasGlyphs; ++missing) {
        const uint32_t sheet = ld32(font_records[missing] + 0x14);
        st32(font_records[missing] + 0x14, 0);
        const auto without = button_glyphs::button_atlas(font_records);
        st32(font_records[missing] + 0x14, sheet);
        const size_t others = size_t(button_glyphs::atlas_row_top(20)) * button_glyphs::kAtlasWidth * 4;  // rows 0-19
        assert(without.size() == composed.size() && !std::memcmp(without.data(), composed.data(), others));
    }
    // A font letter without a full-coverage core (an empty glyph in a modded font) draws the stroke
    // letter too, as a missing one does, never a blank button.
    {
        const uint32_t sheet = ld32(font_records[8] + 0x14), cell_y = ld16(font_records[8] + 14);
        st16(font_records[8] + 14, 20);  // an empty part of the sheet
        const auto faint = button_glyphs::button_atlas(font_records);
        st16(font_records[8] + 14, cell_y);
        st32(font_records[8] + 0x14, 0);
        const auto without = button_glyphs::button_atlas(font_records);
        st32(font_records[8] + 0x14, sheet);
        assert(!faint.empty() && faint == without);
        // the font's stand-in for a letter it lacks counts as missing too
        assert(button_glyphs::button_atlas(font_records, true, font_records[8]) == without);
        assert(button_glyphs::button_atlas(font_records, true, font_records[11]) != composed);
        // A, B, L and R as well, in the GameCube cells only: the shared rows keep the font's glyph
        // (A given a mask with a full-coverage core here, so its font letter differs from the stroke)
        // (and a left bearing of its own, which the letter shape ignores, so A's record matches no other)
        const uint16_t a_x = ld16(font_records[6] + 12);
        const uint8_t a_left = ld8(font_records[6] + 4);
        st16(font_records[6] + 12, ld16(font_records[11] + 12));
        st8(font_records[6] + 4, 7);
        const auto a_font = button_glyphs::button_atlas(font_records);
        const auto a_stroke = button_glyphs::button_atlas(font_records, true, font_records[6]);
        st16(font_records[6] + 12, a_x);
        st8(font_records[6] + 4, a_left);
        const size_t shared = size_t(button_glyphs::atlas_row_top(20)) * button_glyphs::kAtlasWidth * 4;
        assert(!std::memcmp(a_font.data(), a_stroke.data(), shared) && a_font != a_stroke);
    }
    constexpr int C = button_glyphs::atlas_cell_size(20);  // a GameCube cell
    auto row_has = [&](int row, uint32_t rgba) {
        for (int y=0; y<C; ++y) for (int x=0; x<C; ++x) {
            const size_t p=(size_t(button_glyphs::atlas_row_top(row)+y)*button_glyphs::kAtlasWidth+x)*4;
            if (composed[p]==(rgba>>24) && composed[p+1]==((rgba>>16)&255) &&
                composed[p+2]==((rgba>>8)&255) && composed[p+3]==(rgba&255)) return true;
        }
        return false;
    };
    // The GameCube cells hold their colours linearised (the game shows the sheet through an sRGB
    // encode); black, white and alpha are unchanged by that.
    using button_glyphs::sheet_colour;
    assert(sheet_colour(0x42C7A3FF) == 0x0E925DFF && sheet_colour(0xFFFFFF66) == 0xFFFFFF66 && sheet_colour(0x00000073) == 0x00000073);
    assert(row_has(button_glyphs::gamecube_row(0),sheet_colour(button_glyphs::kGameCubeA)));
    assert(row_has(button_glyphs::gamecube_row(1),sheet_colour(button_glyphs::kGameCubeB)));
    assert(row_has(button_glyphs::gamecube_row(2),sheet_colour(button_glyphs::kGameCubeItem)));
    assert(row_has(button_glyphs::gamecube_shoulder_row(1),sheet_colour(button_glyphs::kGameCubeZ)));
    // the cluster's A: its disc inside a see-through white ring
    assert(row_has(button_glyphs::gamecube_ring_row(),sheet_colour(button_glyphs::kGameCubeA)) &&
           row_has(button_glyphs::gamecube_ring_row(),0xFFFFFF66));
    // column 1 of the GameCube rows: the text badges, in the GameCube's text-icon colours (the
    // C-stick and Start rows are badges in both columns)
    auto badge_has = [&](int row, uint32_t rgba) {
        for (int y=0; y<C; ++y) for (int x=C; x<2*C; ++x) {
            const size_t p=(size_t(button_glyphs::atlas_row_top(row)+y)*button_glyphs::kAtlasWidth+x)*4;
            if (composed[p]==(rgba>>24) && composed[p+1]==((rgba>>16)&255) &&
                composed[p+2]==((rgba>>8)&255) && composed[p+3]==(rgba&255)) return true;
        }
        return false;
    };
    using button_glyphs::kGameCubeBadgeColour;
    for (int face = 0; face < 4; ++face) {
        assert(badge_has(button_glyphs::gamecube_row(face),sheet_colour(kGameCubeBadgeColour[face])));
        assert(badge_has(button_glyphs::gamecube_row(face),0x000000FF));  // outline, letter and shadow
    }
    assert(!badge_has(button_glyphs::gamecube_row(0),sheet_colour(button_glyphs::kGameCubeA)));
    assert(badge_has(button_glyphs::gamecube_shoulder_row(1),sheet_colour(kGameCubeBadgeColour[button_glyphs::kBadgeZ])));
    assert(badge_has(button_glyphs::gamecube_shoulder_row(3),sheet_colour(kGameCubeBadgeColour[button_glyphs::kBadgeR])) &&
           !badge_has(button_glyphs::gamecube_shoulder_row(3),sheet_colour(kGameCubeBadgeColour[button_glyphs::kBadgeZ])));
    assert(row_has(button_glyphs::gamecube_cstick_row(),sheet_colour(kGameCubeBadgeColour[button_glyphs::kBadgeCStick])) &&
           badge_has(button_glyphs::gamecube_cstick_row(),sheet_colour(kGameCubeBadgeColour[button_glyphs::kBadgeCStick])));
    assert(row_has(button_glyphs::gamecube_start_row(),sheet_colour(kGameCubeBadgeColour[button_glyphs::kBadgeStart])));
    assert(row_has(button_glyphs::gamecube_flat_z_row(),sheet_colour(button_glyphs::kGameCubeZ)));
    assert(badge_has(button_glyphs::gamecube_star_row(true),sheet_colour(kGameCubeBadgeColour[button_glyphs::kBadgeStar])) &&
           badge_has(button_glyphs::gamecube_star_row(true),0x000000FF));
    // the parry A's star: mint with a black edge, with the cluster's ring around it or without
    for (bool ring : {true, false}) {
        const int row = button_glyphs::gamecube_star_row(ring);
        assert(row_has(row,0x000000FF) && row_has(row,0xFFFFFF66) == ring);
        assert(!row_has(row,sheet_colour(button_glyphs::kGameCubeA)));
        const auto pixel = [&](float x, float y) { return button_glyphs::gamecube_star(ring,x,y); };
        const uint32_t centre_left = pixel(22,32);  // beside the letter
        assert((centre_left & 255) == 255 && (centre_left >> 24) > 0x80 && ((centre_left >> 16) & 255) > 0xD0);
        // a spike reaches past the ring (26.3); a valley beside it doesn't
        const float a = 3.14159265f / 8;
        assert((pixel(31.5f+28.f,31.5f) & 255) == 255);
        assert((pixel(31.5f+28.f*std::cos(a),31.5f+28.f*std::sin(a)) & 255) == 0);
        // lit from the upper left: that side's bevel is brighter than the lower right's
        assert(((pixel(19,19) >> 16) & 255) > ((pixel(44,44) >> 16) & 255) + 60);
    }
    // the live atlas, this look's: the rows other than the GameCube's
    assert(!std::memcmp(composed.data(),mem::ptr(image),size_t(button_glyphs::atlas_row_top(20))*button_glyphs::kAtlasWidth*4));
    // ZR must be R (a grey plate), R must be Z (the purple bar); their letters come from the font
    assert(row_has(button_glyphs::gamecube_shoulder_row(3),sheet_colour(button_glyphs::kGameCubeShoulder)) &&
           !row_has(button_glyphs::gamecube_shoulder_row(3),sheet_colour(button_glyphs::kGameCubeZ)));
    // both plates carry their dark letter
    assert(row_has(button_glyphs::gamecube_shoulder_row(0),sheet_colour(0x34363BFF)) &&
           row_has(button_glyphs::gamecube_shoulder_row(3),sheet_colour(0x34363BFF)));
    // the bare shoulder cells (rows 0-3, column 1) have antialiased edges
    bool antialias = false;
    for (int y = 0; y < 4*64; y++) for (int x = 64; x < 2*64; x++) {
        const uint8_t alpha = composed[(size_t(y)*button_glyphs::kAtlasWidth+x)*4+3];
        antialias |= alpha > 0 && alpha < 255;
    }
    assert(antialias);
    const uint32_t pixel = base + 0x5000 + 8192 + 23*256;
    const uint8_t coverage = ld8(pixel);
    st8(pixel,coverage/2);
    assert(button_glyphs::button_atlas(font_records) != composed);
    st8(pixel,coverage);
    auto image_data = std::vector<uint8_t>(16384);
    std::memcpy(image_data.data(),mem::ptr(base+0x5000),image_data.size());
    // An asymmetric native-sheet gradient locks down both axes independently: stored Y
    // increases upward, X increases rightward. The composed caption must be top-down,
    // with neither a horizontal mirror nor a reversal of the letter/digit order.
    for (uint32_t glyph = 0; glyph < 4; glyph++) for (uint32_t y = 0; y < 9; y++) for (uint32_t x = 0; x < 6; x++)
        st8(base+0x5000+8192+(23+y)*256+glyph*8+x,20+x*20+y*12);
    const auto oriented = button_glyphs::button_atlas(font_records);
    assert(oriented.size() == composed.size());
    auto alpha_at = [&](uint32_t x, uint32_t y) { return oriented[((button_glyphs::atlas_row_top(3)+y)*button_glyphs::kAtlasWidth+64+x)*4+3]; };
    assert(alpha_at(8,10) > alpha_at(8,52));  // top samples high native Y
    assert(alpha_at(20,10) > alpha_at(8,10)); // right samples high native X
    std::memcpy(mem::ptr(base+0x5000),image_data.data(),image_data.size());
    // Packed RG4 alpha sheets use two logical pixels per physical texel, through the
    // sampler component map. This is the core font's packed-alpha path, not just RGBA images.
    st32(base+0xD010+4,16); st32(base+0xD010+0x14,2); st32(base+0xD010+0x84,0x00010203);
    for (uint32_t y = 0; y < 32; y++) for (uint32_t x = 0; x < 16; x++)
        st8(base+0x5000+8192+y*256+x,(image_data[8192+y*256+x*2]&0xF0)|(image_data[8192+y*256+x*2+1]>>4));
    assert(!button_glyphs::button_atlas(font_records).empty());
    // The real CKingMain HUD font uses BC4, not an uncompressed alpha bitmap. Exercise
    // compressed blocks, interpolated alpha and a nonzero font page at the same seam.
    st32(base+0xD010+4,32); st32(base+0xD010+0x14,0x34);
    st32(base+0xD010+0x3C,8); st32(base+0xD010+0x20,1024); st32(base+0xD010+0x84,0x05050500);
    for (uint32_t block = 0; block < 128; block++) {
        const uint32_t address = base+0x5000+block*8;
        st8(address,255); st8(address+1,0);
        uint64_t indices = 0;
        for (uint32_t pixel = 0; pixel < 16; pixel++) indices |= uint64_t((pixel+block)%8) << (pixel*3);
        for (uint32_t byte = 0; byte < 6; byte++) st8(address+2+byte,indices>>(byte*8));
    }
    const auto bc4 = button_glyphs::button_atlas(font_records);
    assert(bc4.size() == composed.size());
    bool bc4_edges = false;
    for (int y = 0; y < 4*64; y++) for (int x = 64; x < 2*64; x++) {
        const uint8_t alpha = bc4[(size_t(y)*button_glyphs::kAtlasWidth+x)*4+3];
        bc4_edges |= alpha > 0 && alpha < 255;
    }
    assert(bc4_edges);
    st32(base+0xD010+4,32); st32(base+0xD010+0x14,1); st32(base+0xD010+0x84,0x05050500);
    st32(base+0xD010+0x3C,256); st32(base+0xD010+0x20,16384);
    std::memcpy(mem::ptr(base+0x5000),image_data.data(),image_data.size());

    // Plain HUD text is a separate path: R and ZR must become complete R1/R2 labels in
    // their existing backgrounds, without modifying the game's source text or glyph metrics.
    expect_frame = false;
    for (int shoulder = 0; shoulder < 4; shoulder++) {
        const char* text_names[] = {"T_L_00", "T_R_00", "T_ZL_00", "T_ZR_00"};
        const char* parent_names[] = {"P_L_00", "P_R_00", "P_ZL_00", "P_ZR_00"};
        std::strcpy((char*)mem::ptr(text_box + 0x80), text_names[shoulder]);
        std::strcpy((char*)mem::ptr(picture + 0x80), parent_names[shoulder]);
        st32(text_box + 0x0C, picture); stf32(picture + 0x3C, 68);
        st32(text_box + 0xB4, base + 0xE100);
        st32(text_box + 0xA4, base + 0xB000);
        const uint32_t count = shoulder < 2 ? 1 : 2;
        st16(text_box + 0xCE, count);
        st16(base + 0xB000, shoulder < 2 ? (shoulder & 1 ? 'R' : 'L') : 'Z');
        st16(base + 0xB002, shoulder < 2 ? 0 : (shoulder & 1 ? 'R' : 'L'));
        st16(base + 0xB004, 0);
        st16(list + 4, 0); st8(list + 6, 0);
        layout(input_map::FaceLayout::kPosition);
        for (uint32_t i = 0; i < count; i++) print(ld16(base + 0xB000 + i*2));
        // Realistic narrow text glyphs, unlike the square icon-font cells above.
        for (uint32_t i = 0; i < count; i++) {
            stf32(first_quad + i*0x30, count == 1 ? 26 : (i == 0 ? 20 : 24));
            stf32(first_quad + i*0x30 + 4, 40);
            stf32(first_quad + i*0x30 + 8, i*22);
        }
        label_centre = count == 1 ? 13 : 23;
        std::array<uint8_t, 2*0x30> quads;
        std::memcpy(quads.data(), mem::ptr(first_quad), quads.size());
        auto textbox_draw = [](Cpu* c) { draw(); c->r[3] = 0xC005; };
        for (auto mode : {input_map::FaceLayout::kPosition, input_map::FaceLayout::kLabels,
                         input_map::FaceLayout::kLabels, input_map::FaceLayout::kPosition}) {
            layout(mode);
            Cpu c{}; c.r[3] = text_box;
            button_glyphs::draw_text_box(&c, textbox_draw);
            assert(c.r[3] == 0xC005);
            assert(ld16(list + 4) == count);
            assert(ld32(list + 0x0C) == (expect_names ? 4 : count*4));
            assert(ld32(text_box + 0xA4) == base + 0xB000 && ld16(text_box + 0xCE) == count);
            for (uint32_t i = 0; i < count*0x30; i++)
                if (i % 0x30 != 0x2F) assert(ld8(first_quad + i) == quads[i]);
        }
        layout(input_map::FaceLayout::kLabels);
        Cpu c{}; c.r[3] = text_box;
        button_glyphs::draw_text_box(&c, textbox_draw);
        st32(list + 0x20, base + 0xC000);  // a cached atlas pointer restored from a previous host
        const unsigned before = text_draws;
        c.r[3] = text_box;
        button_glyphs::draw_text_box(&c, textbox_draw);
        assert(text_draws == before + 1);
    }
    // A mod/ordinary text using "RB" in a similarly named pane is not a Nintendo R label.
    std::strcpy((char*)mem::ptr(text_box + 0x80), "T_R_00");
    std::strcpy((char*)mem::ptr(picture + 0x80), "P_R_00");
    st16(text_box + 0xCE, 2); st16(base + 0xB000, 'R'); st16(base + 0xB002, 'B');
    st16(list + 4, 0); st8(list + 6, 0);
    print('R'); print('B');
    Cpu other{}; other.r[3] = text_box;
    button_glyphs::draw_text_box(&other, [](Cpu*) { draw(); });
    assert(button_glyphs::marked_shoulder(ld8(first_quad + 0x2F)) == -1);
    assert(ld32(list + 0x0C) == 8 && ld16(list + 4) == 2);
    expect_frame = true;
}

void font_fallback_test() {
    st32(writer + 0x2C,list); st32(text_box + 0xFC,list); st32(list,8);
    std::strcpy((char*)mem::ptr(text_box+0x80),"T_ZR_00");
    std::strcpy((char*)mem::ptr(picture+0x80),"P_ZR_00");
    st32(text_box+0x0C,picture); stf32(picture+0x3C,68);
    st32(text_box+0xB4,base+0xE100); st32(text_box+0xA4,base+0xB000);
    st16(text_box+0xCE,2); st16(base+0xB000,'Z'); st16(base+0xB002,'R');
    st16(list+4,0); st8(list+6,0);
    print('Z'); print('R');
    stf32(first_quad,20); stf32(first_quad+0x30,24); stf32(first_quad+0x38,22);
    layout(input_map::FaceLayout::kLabels);
    font_available = false;
    st32(base+0xE108,0); // font is not yet loaded
    auto draw_box = [] { Cpu c{}; c.r[3]=text_box; button_glyphs::draw_text_box(&c,[](Cpu*) { draw(); }); };
    draw_box();
    assert(ld16(list+4)==2 && ld32(list+0x0C)==8);
    unsigned draws=text_draws;
    const unsigned queries=font_queries;
    draw_box();
    assert(text_draws==draws && font_queries==queries);
    st32(list+0x20,base+0xC000); // restored foreign atlas while the font is unavailable
    draw_box();
    assert(text_draws==draws+1 && ld16(list+4)==2 && ld32(list+0x0C)==8);
    assert(ld32(list+0x20)==base+0xD000);
    draws=text_draws;
    // Loaded but unsupported resource: one attempt, retain both original characters and
    // reuse the clean cache thereafter. Switching to a new resource retries successfully.
    st32(base+0xE108,base+0xF100); st32(base+0xD010+0x14,0x3F);
    draw_box();
    assert(ld16(list+4)==2 && ld32(list+0x0C)==8);
    const unsigned failed_queries=font_queries;
    draw_box(); assert(font_queries==failed_queries && text_draws==draws);
    st32(base+0xE108,base+0xF000); st32(base+0xD010+0x14,1);
    font_available = true; expect_frame = false; label_centre = 23;
    draw_box();
    assert(ld16(list+4)==2 && ld32(list+0x0C)==4);
    assert(text_draws==draws+1);
    expect_frame = true;
    std::memset(mem::ptr(text_box+0x80),0,24);
}

// The Automatic preset resolves to a concrete layout. A pad whose labels resolve to by label
// must get the same in-game treatment as the manual preset, and one resolving to by position
// must stay stock: xbox_style() follows face_layout(), which reports the resolved shape.
void automatic_test() {
    using FL = input_map::FaceLabel;
    const FL xbox[4] = {FL::kA, FL::kB, FL::kX, FL::kY};
    const FL nintendo[4] = {FL::kB, FL::kA, FL::kY, FL::kX};  // Switch Pro prints B A Y X

    input_map::note_face_labels(xbox);
    auto mapping = input_map::Mapping::defaults();
    input_map::set_face_auto(mapping, true);
    assert(mapping.face_auto);
    assert(input_map::face_layout(mapping) == input_map::FaceLayout::kLabels);
    input_map::set_current(mapping, false);
    expect_current();
    assert(expect_xbox && expect_tint);
    st16(list + 4, 0); st8(list + 6, 0);
    print(0xE000);
    assert(button_glyphs::marked_face(ld8(first_quad + 0x2F)) == 0);
    draw();

    std::memset(mem::ptr(picture), 0, 0xC0);
    std::strcpy((char*)mem::ptr(picture + 0x80), "P_B_00");
    picture_face = 1;
    for (uint32_t i = 0; i < 4; i++) st32(picture + 0xA8 + i * 4, corners[i]);
    Cpu c{};
    c.r[3] = picture;
    hook_02874D54(&c);
    assert(c.r[3] == 0xC003);
    // #584: Face button colours: GameCube keeps the Xbox letters and spots; the pictures take the
    // GameCube palette (the stub checks each corner against tint(..., true)), and the change rebuilds
    {
        auto gc = mapping;
        gc.face_colours = input_map::Mapping::FaceColours::kGameCube;
        input_map::set_current(gc, false);
        expect_current();
        assert(expect_xbox && expect_tint && expect_gc_palette);
        for (int f = 0; f < 4; ++f) {
            constexpr const char* names[] = {"P_A_00", "P_B_00", "P_X_00", "P_Y_00"};
            std::strcpy((char*)mem::ptr(picture + 0x80), names[f]);
            picture_face = f;
            for (uint32_t i = 0; i < 4; i++) st32(picture + 0xA8 + i * 4, corners[i]);
            Cpu g{};
            g.r[3] = picture;
            hook_02874D54(&g);
            for (uint32_t i = 0; i < 4; i++) assert(ld32(picture + 0xA8 + i * 4) == corners[i]);  // restored after the draw
        }
        input_map::set_current(mapping, false);
        expect_current();
        assert(!expect_gc_palette);
    }

    // A Nintendo pad on Automatic resolves to by position: the prompts keep the stock colours.
    input_map::note_face_labels(nintendo);
    auto stock = input_map::Mapping::defaults();
    input_map::set_face_auto(stock, true);
    assert(input_map::face_layout(stock) == input_map::FaceLayout::kPosition);
    input_map::set_current(stock, false);
    expect_current();
    assert(!expect_xbox && !expect_tint);
    std::strcpy((char*)mem::ptr(picture + 0x80), "P_A_00");
    picture_face = 0;
    for (uint32_t i = 0; i < 4; i++) st32(picture + 0xA8 + i * 4, corners[i]);
    std::array<uint8_t, 0xC0> stock_picture;
    std::memcpy(stock_picture.data(), mem::ptr(picture), stock_picture.size());
    Cpu c2{};
    c2.r[3] = picture;
    hook_02874D54(&c2);
    assert(!std::memcmp(stock_picture.data(), mem::ptr(picture), stock_picture.size()));

    layout(input_map::FaceLayout::kPosition);  // leave the manual default for later tests
}

void gamecube_picture_test() {
    input_map::note_gamecube(true);
    auto mapping = input_map::Mapping::defaults();
    input_map::apply_face_layout(mapping, input_map::FaceLayout::kLabels);
    mapping.prompts = input_map::Mapping::Prompts::kGameCube;
    input_map::set_current(mapping, false);
    expect_current();
    assert(input_map::active_prompt_style().face == input_map::FaceStyle::kGameCube);

    std::memset(mem::ptr(picture), 0, 0xC0);
    std::strcpy((char*)mem::ptr(picture + 0x80), "P_X_00");
    picture_face = 2;
    for (uint32_t i = 0; i < 4; ++i) st32(picture + 0xA8 + i * 4, corners[i]);
    st32(picture + 0xA4, gamecube_material);
    st32(gamecube_material + 0x28, stock_picture_texture);
    expect_gamecube_picture_texture = true;
    Cpu c{}; c.r[3] = picture;
    hook_02874D54(&c);
    expect_gamecube_picture_texture = false;
    assert(ld32(gamecube_material + 0x28) == stock_picture_texture);

    for (const char* name : {"P_A_00","P_B_00","P_Y_00","P_ASpecial_00"}) {
        std::strcpy((char*)mem::ptr(picture + 0x80), name);
        picture_face = button_glyphs::face_picture(name);
        expect_gamecube_picture_texture = true;
        Cpu face{}; face.r[3] = picture;
        hook_02874D54(&face);
        expect_gamecube_picture_texture = false;
        assert(ld32(gamecube_material + 0x28) == stock_picture_texture);
    }
    input_map::note_gamecube(false);
    input_map::set_current(input_map::Mapping::defaults(), false);
    expect_current();
}

// Per-controller bindings: the prompts follow the controller in use. Two pads with different face
// bindings (one with A and B swapped, one with X and Y), pressed in turn: each print of the Wii U A
// and X icons draws the button that controller has them on; a controller without bindings of its
// own, or none (keyboard only), the shared ones. No set_current in between: the switch alone must
// renew the cached style.
void active_controller_test() {
    const auto previous = input_map::current();
    const uint32_t previous_list = ld32(writer + 0x2C);
    st32(writer + 0x2C, 0);
    auto mapping = input_map::Mapping::defaults();
    input_map::apply_face_layout(mapping, input_map::FaceLayout::kLabels);
    mapping.prompts = input_map::Mapping::Prompts::kXbox;
    input_map::Mapping::Controller one, two;
    one.guid = "03000000000000000000000000000001";
    one.name = "Pad One";
    one.pad = mapping.pad;
    std::swap(one.pad[input_map::kA], one.pad[input_map::kB]);
    two.guid = "03000000000000000000000000000002";
    two.name = "Pad Two";
    two.pad = mapping.pad;
    std::swap(two.pad[input_map::kX], two.pad[input_map::kY]);
    mapping.controllers = {one, two};
    input_map::set_active_controller("", "");
    input_map::set_current(mapping, false);
    const auto drawn = [](uint32_t icon, uint32_t want) {
        expected_plain = (int)want;
        print(icon);
        expected_plain = -1;
    };
    drawn(0xE000, 0xE000); drawn(0xE002, 0xE002);  // keyboard only: the shared bindings
    input_map::set_active_controller(one.guid, one.name);
    drawn(0xE000, 0xE001); drawn(0xE001, 0xE000); drawn(0xE002, 0xE002);
    input_map::set_active_controller(two.guid, two.name);
    drawn(0xE000, 0xE000); drawn(0xE002, 0xE003); drawn(0xE003, 0xE002);
    input_map::set_active_controller("03000000000000000000000000000003", "Pad Three");
    drawn(0xE000, 0xE000); drawn(0xE002, 0xE002);
    input_map::set_active_controller(one.guid, one.name);
    drawn(0xE000, 0xE001);
    input_map::set_active_controller("", "");
    drawn(0xE000, 0xE000);
    st32(writer + 0x2C, previous_list);
    input_map::set_current(previous, false);
    expect_current();
}

// #143: the prompt options. Each applies to text that is already cached (no new Print calls),
// a change between two restyled looks rebuilds each text once, and an unchanged look reuses it.
void set_options(input_map::FaceLayout face, input_map::Mapping::Prompts prompts, input_map::Mapping::ShoulderNames names,
                 bool colours) {
    auto mapping = input_map::Mapping::defaults();
    input_map::apply_face_layout(mapping, face);
    mapping.prompts = prompts;
    mapping.shoulder_names = names;
    mapping.face_colours = colours ? input_map::Mapping::FaceColours::kXbox : input_map::Mapping::FaceColours::kOff;
    input_map::set_current(mapping, false);
    expect_current();
}

void dialog_draw_counts_once() {
    const unsigned before = prints, draws = text_draws;
    draw();
    assert(prints == before && text_draws == draws + 1);
    draw();  // the next frame reuses the vertices
    assert(text_draws == draws + 1);
}

void options_test() {
    using P = input_map::Mapping::Prompts;
    using N = input_map::Mapping::ShoulderNames;
    using F = input_map::FaceLayout;
    const input_map::FaceLabel xbox_labels[4] = {input_map::FaceLabel::kA, input_map::FaceLabel::kB,
                                                  input_map::FaceLabel::kX, input_map::FaceLabel::kY};
    input_map::note_face_labels(xbox_labels);
    // A dialog with the four face icons and the four shoulder icons, cached once.
    st32(writer + 0x2C, list); st32(text_box + 0xFC, list); st32(list, 8);
    std::memset(mem::ptr(text_box + 0x80), 0, 24);
    st32(text_box + 0x0C, 0);
    set_options(F::kLabels, P::kAuto, N::kAuto, true);
    st16(list + 4, 0); st8(list + 6, 0);
    for (uint32_t face = 0; face < 4; face++) print(0xE000 + face);
    for (uint32_t shoulder = 0; shoulder < 4; shoulder++) print(0xE083 + shoulder);
    draw();
    assert(expect_tint && expect_names == 2 && expect_shapes < 0);

    // a) white face buttons at the Xbox positions: no tint on icons or pictures, cluster still moves
    calculate(true);
    const Point moved = position(face_panes[0]);
    set_options(F::kLabels, P::kAuto, N::kAuto, false);
    assert(expect_xbox && !expect_tint && expect_names == 2);
    dialog_draw_counts_once();
    // The draw path's thread-local style cache must refresh when only GameCube detection changes.
    // set_current is intentionally absent here, matching adapters that keep the active profile.
    input_map::note_gamecube(true);
    expect_current();
    assert(expect_shapes == 2);
    st16(list + 4, 0); st8(list + 6, 0); print(0xE000); draw();
    const input_map::FaceLabel nintendo_labels[4] = {input_map::FaceLabel::kB, input_map::FaceLabel::kA,
                                                      input_map::FaceLabel::kY, input_map::FaceLabel::kX};
    input_map::note_face_labels(nintendo_labels);
    assert(drawn_sheet == atlas);
    input_map::note_gamecube(false);
    expect_current();
    assert(expect_xbox && !expect_tint && expect_shapes < 0);
    st16(list + 4, 0); st8(list + 6, 0); print(0xE000); draw();
    calculate(true);
    same_point(position(face_panes[0]), moved);
    std::memset(mem::ptr(picture), 0, 0xC0);
    std::strcpy((char*)mem::ptr(picture + 0x80), "P_Y_00");
    picture_face = 3;
    for (uint32_t i = 0; i < 4; i++) st32(picture + 0xA8 + i * 4, corners[i]);
    { Cpu c{}; c.r[3] = picture; hook_02874D54(&c); }

    // b) shoulder names: today's L1/R1/L2/R2, the game's own, and a fixed choice by position
    set_options(F::kLabels, P::kAuto, N::kNumbered, true);
    assert(expect_names == 1);
    dialog_draw_counts_once();
    set_options(F::kLabels, P::kAuto, N::kNintendo, true);
    assert(expect_names == 0 && expect_tint);
    dialog_draw_counts_once();
    set_options(F::kPosition, P::kAuto, N::kXbox, true);
    assert(expect_names == 2 && !expect_tint && !expect_xbox);
    dialog_draw_counts_once();
    set_options(F::kLabels, P::kOriginal, N::kAuto, true);  // the game's look entirely
    assert(!expect_xbox && !expect_tint && !expect_names && expect_shapes < 0);
    dialog_draw_counts_once();

    // Nintendo (#584): the game's letters at the game's places and its shoulder names, tinted or white.
    // The pad here is a Nintendo one, so by label puts the Wii U's A on its bottom button, printed B.
    set_options(F::kPosition, P::kNintendo, N::kAuto, true);
    assert(expect_tint && expect_names == 0 && expect_shapes < 0 && (expected_buttons == std::array<int, 4>{0, 1, 2, 3}));
    dialog_draw_counts_once();
    calculate(true);
    const Point game_a = position(face_panes[0]);
    set_options(F::kPosition, P::kOriginal, N::kAuto, true);
    dialog_draw_counts_once();
    calculate(true);
    same_point(position(face_panes[0]), game_a);
    set_options(F::kPosition, P::kNintendo, N::kAuto, false);
    assert(!expect_tint && expect_names == 0);
    dialog_draw_counts_once();
    set_options(F::kLabels, P::kNintendo, N::kAuto, true);
    assert((expected_buttons == std::array<int, 4>{1, 0, 3, 2}) && expected_spots == expected_buttons);
    calculate(true);
    same_point(position(face_panes[0]), moved);  // where the Xbox look by label draws A: the bottom

    // c) PlayStation shapes, coloured and plain; the HUD pictures keep their own colours
    set_options(F::kLabels, P::kPlayStation, N::kAuto, true);
    assert(expect_shapes == 1 && expect_names == 1 && expect_xbox && !expect_tint);
    dialog_draw_counts_once();
    { Cpu c{}; c.r[3] = picture; hook_02874D54(&c); }
    set_options(F::kLabels, P::kPlayStation, N::kAuto, false);
    assert(expect_shapes == 0);
    dialog_draw_counts_once();
    // ... and by position the game's prompts stay (they already match the pad's positions)
    set_options(F::kPosition, P::kPlayStation, N::kAuto, true);
    assert(expect_shapes == 1 && expect_names == 1 && !expect_xbox);
    dialog_draw_counts_once();

    // the HUD's face letter on its button picture becomes the bare shape, square and centred
    std::strcpy((char*)mem::ptr(text_box + 0x80), "T_B_00");
    std::strcpy((char*)mem::ptr(picture + 0x80), "P_B_00");
    st32(text_box + 0x0C, picture);
    st32(text_box + 0xB4, base + 0xE100);
    st32(text_box + 0xA4, base + 0xB000);
    st16(text_box + 0xCE, 1); st16(base + 0xB000, 'B'); st16(base + 0xB002, 0);
    set_options(F::kLabels, P::kPlayStation, N::kAuto, true);
    st16(list + 4, 0); st8(list + 6, 0);
    print('B');
    stf32(first_quad, 20); stf32(first_quad + 4, 40); stf32(first_quad + 8, 5); stf32(first_quad + 0x0C, -20);
    std::array<uint8_t, 0x30> letter;
    std::memcpy(letter.data(), mem::ptr(first_quad), letter.size());
    hud_letter = true;
    auto draw_letter = [] { Cpu c{}; c.r[3] = text_box; button_glyphs::draw_text_box(&c, [](Cpu*) { draw(); }); };
    for (auto colours : {true, false, true}) {
        set_options(F::kLabels, P::kPlayStation, N::kAuto, colours);
        draw_letter();
        assert(button_glyphs::marked_face(ld8(first_quad + 0x2F)) == 1);
        for (uint32_t i = 0; i < 0x2C; i++) assert(ld8(first_quad + i) == letter[i]);  // authored quad restored
        // drawn as a 32x32 square (0.8 of the letter height) on the letter's centre, from the atlas
        assert(drawn_sheet == (colours ? atlas : atlas + 0x100));
        assert(drawn_quad[0] == 32 && drawn_quad[1] == 32);
        assert(drawn_quad[2] + drawn_quad[0]*0.5f == 15 && drawn_quad[3] + drawn_quad[1]*0.5f == 0);
    }
    // in the Xbox look the HUD letter keeps its ink: only the picture behind it is coloured
    set_options(F::kLabels, P::kXbox, N::kAuto, true);
    draw_letter();
    assert(drawn_sheet == base + 0xD000 && drawn_quad[0] == 20 && drawn_quad[1] == 40);
    // CommandA_00: its normal face letter and picture are siblings, not parent/child.
    // Exercise all faces through the production TextBox wrapper in both PS styles and stock.
    constexpr uint32_t hint_root = base + 0xC000;
    constexpr const char* letters[] = {"T_A_00", "T_B_00", "T_X_00", "T_Y_00"};
    constexpr const char* pictures[] = {"P_A_00", "P_B_00", "P_X_00", "P_Y_00"};
    for (int face = 0; face < 4; face++) {
        pane(hint_root, "N_Center_01", 0, 0);
        pane(picture, pictures[face], 0, 0);
        for (uint32_t i = 0; i < 4; i++) st32(picture + 0xA8 + i*4, corners[i]);
        child(hint_root, picture);
        child(hint_root, text_box);
        std::strcpy((char*)mem::ptr(text_box + 0x80), letters[face]);
        st16(base + 0xB000, "ABXY"[face]);
        for (auto prompts : {P::kPlayStation, P::kXbox, P::kGameCube, P::kOriginal}) {
            for (bool colours : {true, false}) {
                set_options(F::kLabels, prompts, N::kAuto, colours);
                st16(list + 4, 0); st8(list + 6, 0);
                print("ABXY"[face]);
                draw_letter();
                draw_letter();  // also exercise the cached-list recognition path
                assert(button_glyphs::marked_face(ld8(first_quad + 0x2F)) == face);
                assert(drawn_sheet == (prompts == P::kPlayStation ? (colours ? atlas : atlas + 0x100)
                    : prompts == P::kGameCube ? atlas : base + 0xD000));
                picture_face = face;
                Cpu c{}; c.r[3] = picture; hook_02874D54(&c);
            }
        }
    }
    // Special A uses T_A_01 on P_ASpecial_00 in both HD command layouts.
    std::strcpy((char*)mem::ptr(text_box + 0x80), "T_A_01");
    std::strcpy((char*)mem::ptr(picture + 0x80), "P_ASpecial_00");
    st32(text_box + 0x0C, picture); st16(base + 0xB000, 'A');
    for (bool colours : {true, false}) {
        set_options(F::kLabels, P::kPlayStation, N::kAuto, colours);
        st16(list + 4, 0); st8(list + 6, 0); print('A'); draw_letter();
        assert(button_glyphs::marked_face(ld8(first_quad + 0x2F)) == 0);
        assert(drawn_sheet == (colours ? atlas : atlas + 0x100));
    }
    // A matching letter alone, a wrong sibling, or a similarly named container is insufficient.
    hud_letter = false;
    std::strcpy((char*)mem::ptr(text_box + 0x80), "T_A_00");
    st32(text_box + 0x0C, hint_root);
    for (auto wrong : {"N_Center_01", "N_Center_010"}) {
        std::strcpy((char*)mem::ptr(hint_root + 0x80), wrong);
        std::strcpy((char*)mem::ptr(picture + 0x80), "P_B_00");
        st16(list + 4, 0); st8(list + 6, 0); print('A'); draw_letter(); draw_letter();
        assert(button_glyphs::marked_face(ld8(first_quad + 0x2F)) < 0);
        assert(drawn_sheet == base + 0xD000);
    }
    hud_letter = false;
    std::memset(mem::ptr(text_box + 0x80), 0, 24);
    st32(text_box + 0x0C, 0);

    // Automatic picks the shapes for a PlayStation pad, the Xbox look for any other
    using FL = input_map::FaceLabel;
    const FL ps[4] = {FL::kCross, FL::kCircle, FL::kSquare, FL::kTriangle};
    const FL xbox[4] = {FL::kA, FL::kB, FL::kX, FL::kY};
    input_map::note_face_labels(ps);
    set_options(F::kLabels, P::kAuto, N::kAuto, true);
    assert(expect_shapes == 1 && expect_names == 1);
    st16(list + 4, 0); st8(list + 6, 0);
    for (uint32_t face = 0; face < 4; face++) print(0xE000 + face);
    draw();
    input_map::note_face_labels(xbox);  // a new pad family is a new look, without a settings change
    expect_current();
    assert(expect_tint && expect_shapes < 0);
    dialog_draw_counts_once();

    // the shapes are drawn by the port: present in every cell, distinct per button, coloured or
    // plain, a light disc for dialogs, and independent of the game's font data
    const auto composed = button_glyphs::button_atlas(font_records);
    auto pixel = [&](const std::vector<uint8_t>& a, int row, int column, int x, int y) {
        const int C = button_glyphs::atlas_cell_size(row), S = C / 64;  // 64-unit coordinates in the cell
        const uint8_t* p = &a[((button_glyphs::atlas_row_top(row)+y*S)*button_glyphs::kAtlasWidth+column*C+x*S)*4];
        return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
    };
    std::array<std::vector<uint32_t>, 4> cells;
    for (int face = 0; face < 4; face++) for (bool colour : {true, false}) {
        int ink = 0;
        bool tinted = false;
        for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) {
            const uint32_t p = pixel(composed, button_glyphs::shape_row(face, colour), 1, x, y);
            if ((p & 255) > 128) {
                ink++;
                const uint32_t r = p >> 24, g = (p >> 16) & 255, b = (p >> 8) & 255;
                tinted |= std::max({r, g, b}) - std::min({r, g, b}) > 60;
            }
            if (colour) cells[face].push_back(p);
        }
        assert(ink > 150 && ink < 1500);
        assert(tinted == colour);
        // without colours the bare (HUD) shape is white coverage: the game supplies the colour
        if (!colour)
            for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) {
                const uint32_t p = pixel(composed, button_glyphs::shape_row(face, false), 1, x, y);
                assert((p & 255) == 0 || (p >> 8) == 0xFFFFFF);
            }
        // the disc: light and opaque near its centre and edge, transparent in the cell's corner
        const uint32_t edge = pixel(composed, button_glyphs::shape_row(face, colour), 0, 32 - 17, 29);
        assert((edge & 255) == 255 && (edge >> 24) > 200);
        assert((pixel(composed, button_glyphs::shape_row(face, colour), 0, 1, 1) & 255) == 0);
    }
    for (int a = 0; a < 4; a++) for (int b = a + 1; b < 4; b++) assert(cells[a] != cells[b]);
    // stroke widths: the circle's ring, measured across its left side on the centre row
    auto ring = [&](int column, int y) {
        // ink coverage from the green channel: red ink has little, the disc's light fill a lot
        const float ink = (button_glyphs::kShapeColours[1] >> 16) & 255, fill = 0xF2;
        float width = 0;
        for (int x = column ? 0 : 14; x < 30; x++) {  // the dialog icon: inside its disc rim
            const uint32_t p = pixel(composed, button_glyphs::shape_row(1, true), column, x, y);
            const float a = (p & 255) / 255.0f, g = (p >> 16) & 255;
            width += column ? a : std::clamp((fill - g) / (fill - ink), 0.0f, 1.0f);
        }
        return width;
    };
    assert(std::fabs(ring(1, 32) - button_glyphs::kBareStroke) < 1.0f);
    assert(std::fabs(ring(0, 29) - button_glyphs::kDiscStroke) < 1.0f);
    assert(button_glyphs::kBareStroke >= 8 && button_glyphs::kDiscStroke >= 4);
    // every shape stays inside its button: the bare shape well within the cell, the dialog's
    // within the disc (radius 19.2 for the light fill)
    for (int face = 0; face < 4; face++) for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) {
        if ((pixel(composed, button_glyphs::shape_row(face, true), 1, x, y) & 255) > 0)
            assert(x >= 4 && x < 60 && y >= 4 && y < 60);
        const uint32_t p = pixel(composed, button_glyphs::shape_row(face, true), 0, x, y);
        const float d = std::hypot(x + 0.5f - 32, y + 0.5f - 29);
        if (d > 18.5f && (p & 255) > 0) assert((p >> 24) == ((p >> 16) & 255));  // only grey disc/rim out there
    }
    const uint32_t mask = base + 0x5000 + 8192 + 23*256;
    const uint8_t saved_mask = ld8(mask);
    st8(mask, saved_mask ^ 0x55);
    const auto other_font = button_glyphs::button_atlas(font_records);
    st8(mask, saved_mask);
    const size_t shapes = size_t(button_glyphs::atlas_row_top(8)) * button_glyphs::kAtlasWidth * 4;
    assert(!std::memcmp(other_font.data() + shapes, composed.data() + shapes, shapes));

    layout(F::kPosition);  // leave the manual default for later tests
}

// #143: the colour source of a composed shoulder caption, for every shoulder name choice across
// the prompt options. On a HUD shoulder plate (T_ZR_00 on P_ZR_00) the caption is a coverage glyph
// on the coverage twin with the letter's own vertex colours, so the game draws it like its "ZR"
// (dark on the white plate, dimmed when unassigned). In a dialog it is the framed RGBA picture
// (#141). The game's own names keep the stock glyphs in both.
void shoulder_colour_source_test() {
    using P = input_map::Mapping::Prompts;
    using N = input_map::Mapping::ShoulderNames;
    using F = input_map::FaceLayout;
    st32(writer + 0x2C, list); st32(text_box + 0xFC, list); st32(list, 8);
    auto hud_caption = [](int shoulder) {
        constexpr const char* text_names[] = {"T_L_00", "T_R_00", "T_ZL_00", "T_ZR_00"};
        constexpr const char* picture_names[] = {"P_L_00", "P_R_00", "P_ZL_00", "P_ZR_00"};
        const char letter = shoulder & 1 ? 'R' : 'L';
        std::strcpy((char*)mem::ptr(text_box + 0x80), text_names[shoulder]);
        std::memset(mem::ptr(picture), 0, 0xC0);
        std::strcpy((char*)mem::ptr(picture + 0x80), picture_names[shoulder]);
        st32(text_box + 0x0C, picture); stf32(picture + 0x3C, 68);
        st32(text_box + 0xB4, base + 0xE100); st32(text_box + 0xA4, base + 0xB000);
        const bool prefixed = shoulder >= 2;
        st16(text_box + 0xCE, prefixed ? 2 : 1);
        st16(base + 0xB000, prefixed ? 'Z' : letter);
        if (prefixed) st16(base + 0xB002, letter);
        st16(base + (prefixed ? 4 : 2), 0);
        st16(list + 4, 0); st8(list + 6, 0);
        if (prefixed) print('Z');
        print(letter);
        stf32(first_quad, 20); stf32(first_quad + 4, 40); stf32(first_quad + 8, 0);
        stf32(first_quad + 0x30, 24); stf32(first_quad + 0x34, 40); stf32(first_quad + 0x38, 22);
        // the mock writer leaves bit 0 clear on the first quad: a coverage caption must set it itself
        Cpu c{}; c.r[3] = text_box;
        button_glyphs::draw_text_box(&c, [](Cpu*) { draw(); });
        std::memset(mem::ptr(text_box + 0x80), 0, 24);
        st32(text_box + 0x0C, 0);
    };
    expect_frame = false; label_centre = 23;
    unsigned checked[3] = {};
    for (auto names : {N::kAuto, N::kNintendo, N::kNumbered, N::kXbox})
        for (auto prompts : {P::kOriginal, P::kXbox, P::kPlayStation, P::kAuto})
            for (bool colours : {true, false})
                for (auto face : {F::kPosition, F::kLabels}) {
                    set_options(face, prompts, names, colours);
                    if (names == N::kNintendo) assert(expect_names == 0);
                    if (names == N::kNumbered) assert(expect_names == 1);
                    if (names == N::kXbox) assert(expect_names == 2);
                    // HUD shoulder plate
                    expect_frame = false;
                    hud_caption(3);
                    if (expect_names == 3) {
                        assert(drawn_sheet == atlas && ld8(atlas + 0x0E) == 0);
                        assert((drawn_flags & 1) == 0);  // HUD R uses the RGBA caption path
                        const uint32_t image = ld32(atlas + 0x10 + 0x24);
                        constexpr int row = button_glyphs::gamecube_shoulder_row(3), S = button_glyphs::atlas_cell_size(row) / 64;
                        const size_t p = (size_t(button_glyphs::atlas_row_top(row)+40*S)*button_glyphs::kAtlasWidth+44*S)*4;  // framed R plate
                        const auto* pixels = mem::ptr(image);
                        const uint32_t ink = button_glyphs::sheet_colour(button_glyphs::kGameCubeShoulder);
                        assert(pixels[p] == (ink >> 24) && pixels[p+1] == ((ink >> 16) & 255) && pixels[p+2] == ((ink >> 8) & 255) && pixels[p+3] == 0xFF);
                    } else if (expect_names) {
                        assert(drawn_sheet == atlas + 0x100 && ld8(atlas + 0x100 + 0x0E) == 1);
                        assert((drawn_flags & 1) == 1);
                        assert(drawn_quad[0] <= 68);  // still fits the plate (cell and centre: checked per quad)
                    } else {
                        assert(drawn_sheet == base + 0xD000);  // the game's own "ZR"
                    }
                    // dialog: the framed picture
                    expect_frame = true;
                    st16(list + 4, 0); st8(list + 6, 0);
                    print(0xE086);  // ZR icon
                    draw();
                    if (expect_names) {
                        assert(drawn_sheet == atlas && ld8(atlas + 0x0E) == 0);
                        assert((drawn_flags & 1) == 0);
                    } else {
                        assert(drawn_sheet == base + 0xD000);
                    }
                    checked[expect_names]++;
                }
    // Every HUD shoulder row must take the RGBA vertex path under GameCube prompts, including
    // both letter plates (L/R) and both Z plates (ZL/ZR).
    set_options(F::kLabels, P::kGameCube, N::kAuto, true);
    for (int shoulder = 0; shoulder < 4; ++shoulder) {
        expect_frame = false;
        label_centre = shoulder < 2 ? 10 : 23;
        hud_caption(shoulder);
        assert(drawn_sheet == atlas && ld8(atlas + 0x0E) == 0);
        assert((drawn_flags & 1) == 0);
        assert(button_glyphs::atlas_cell(button_glyphs::gamecube_shoulder_row(shoulder), false).u0 <
               button_glyphs::atlas_cell(button_glyphs::gamecube_shoulder_row(shoulder), false).u1);
    }
    assert(checked[0] && checked[1] && checked[2]);
    expect_frame = true;
    layout(F::kPosition);  // leave the manual default for later tests
}

}  // namespace

extern "C" void f_028766CC_orig(Cpu* c) { matrix(c); }

namespace mem {
uint32_t host_alloc(uint32_t size, uint32_t align) {
    static uint32_t next = base + 0x10000;
    next = (next + align - 1) & ~(align - 1);
    const uint32_t result = next;
    next += size;
    allocated_bytes+=size;
    assert(next <= base + kArena);
    return result;
}
}
extern "C" void imp_gx2_GX2InitTextureRegs(Cpu* c) {
    assert(ld32(c->r[3]) == 5 && ld32(c->r[3] + 12) == 1);
    const uint32_t width = ld32(c->r[3] + 4), height = ld32(c->r[3] + 8);
    assert((width == button_glyphs::kAtlasWidth && height == button_glyphs::kAtlasHeight) || (width == 64 && height == 64) || (width == 1024 && height == 1088));
    assert(ld32(c->r[3] + 0x14) == 0x1A && ld32(c->r[3] + 0x30) == 1);
    assert(ld32(c->r[3] + 0x3C) == width && ld32(c->r[3] + 0x84) == 0x00010203);
    if (width == button_glyphs::kAtlasWidth && height == button_glyphs::kAtlasHeight) {
        // the GameCube look's atlas has its rows from 20 on
        const uint8_t* rows = mem::ptr(ld32(c->r[3] + 0x24)) + size_t(button_glyphs::atlas_row_top(20)) * width * 4;
        const size_t size = size_t(height) * width * 4 - size_t(button_glyphs::atlas_row_top(20)) * width * 4;
        (std::any_of(rows, rows + size, [](uint8_t v) { return v != 0; }) ? atlas.gamecube : atlas.plain) = c->r[3] - 16;
    }
}

extern "C" void imp_gx2_GX2DrawDone(Cpu*) { ++diagram_drains; }
extern "C" void imp_gx2_GX2Invalidate(Cpu* c) {
    assert(c->r[3]==2 && c->r[5]==64*64*4);
    ++diagram_invalidates;
}
extern "C" void ppc_dispatch(Cpu* c) {
    assert(c->pc == 0x0286F7BC && c->r[3] == base + 0xE100);
    constexpr uint32_t characters[] = {'L','R','1','2','B','T','A','3','X','Y','Z','S'};
    if (c->r[5] == 0xFFFF) {  // the font's stand-in for a character it lacks: an empty part of the sheet
        const uint32_t record = c->r[4];
        st8(record + 5,6); st8(record + 6,8); st8(record + 7,9);
        st16(record + 8,32); st16(record + 10,32); st16(record + 12,0); st16(record + 14,20);
        st8(record + 0x13,1); st32(record + 0x14,base + 0xD000);
        c->r[3] = 0xF001; c->r[4] = 0xDEAD;
        return;
    }
    uint32_t index = 0;
    while (index < button_glyphs::kAtlasGlyphs && characters[index] != c->r[5]) index++;
    if (input_map::active_prompt_style().face == input_map::FaceStyle::kKeyboard) index = c->r[5] % 8;
    assert(index < button_glyphs::kAtlasGlyphs);
    const uint32_t record = c->r[4];
    font_records[index] = record;
    font_queries++;
    st8(record + 4,index % 4 == 1 ? 255 : 0);  // signed left bearing
    st8(record + 5,6); st8(record + 6,8); st8(record + 7,9);
    st16(record + 8,32); st16(record + 10,32);
    st16(record + 12,(index % 4)*8); st16(record + 14,0);  // B and T reuse two of the four masks
    st8(record + 0x13,1); st32(record + 0x14,base + 0xD000);
    if (missing_keyboard_glyph && (c->r[5]=='Q' || c->r[5]=='?')) st32(record+0x14,0);
    c->r[3] = 0xF001; c->r[4] = 0xDEAD;  // cloned CPU changes cannot corrupt the draw caller
}


// Whether a pane sits under a pane named N_All_00 (the gameplay cluster's root).
bool in_cluster_tree(uint32_t pane) {
    for (unsigned depth = 0; pane && depth < 16; ++depth, pane = ld32(pane + 0x0C))
        if (!std::strcmp((const char*)mem::ptr(pane + 0x80), "N_All_00")) return true;
    return false;
}

// Simulate the original writer, including a full list and heap reuse that resets quad flags.
extern "C" void f_0286E9F0_orig(Cpu* c) {
    prints++;
    const int face = button_glyphs::face_character(printed_character);
    const auto look = input_map::active_prompt_style();
    assert(c->r[4] == (expected_plain >= 0 ? uint32_t(expected_plain) : face >= 0 && look.face == input_map::FaceStyle::kXbox
                       ? uint32_t(0xE000 + expected_buttons[face]) : printed_character));
    const uint32_t target = ld32(c->r[3] + 0x2C);
    if (target) {
        const uint32_t count = ld16(target + 4);
        if (count < ld32(target)) {
            const uint32_t quad = target + 0xA4 + 0x30 * count;
            std::memset(mem::ptr(quad), 0, 0x30);
            st32(quad + 0x10, authored[0]);
            st32(quad + 0x14, authored[1]);
            stf32(quad, 54); stf32(quad + 4, 54); stf32(quad + 8, count*60);
            st32(quad + 0x28, base + 0xD000);
            st8(quad + 0x2E,1);  // the source font can put the glyph on a nonzero atlas page
            st8(quad + 0x2F, count & 1);  // test both values of the game's colour-font bit
            st16(target + 4, count + 1);
        }
    }
    c->r[3] = 0xC001;
}

// Inspect the colours the actual draw hook supplies to vertex generation.
extern "C" void f_028F7C7C_orig(Cpu* c) {
    if (reenter_build && !inside_build) {
        // Another thread builds the same text while this one has its changes in (#326): it must
        // see the same, singly styled glyphs, and leave this build's changes in place.
        inside_build = true;
        Cpu other = *c;
        hook_028F7C7C(&other);
        inside_build = false;
    }
    if (input_map::active_prompt_style().face == input_map::FaceStyle::kKeyboard) {  // explicit, or Automatic (#731)
        keycap_sheets.clear();
        for (uint32_t i=0;i<ld16(c->r[4]+4);++i) {
            const uint32_t quad=c->r[4]+0xA4+i*0x30;
            const uint8_t flags=ld8(quad+0x2F);
            const bool input = button_glyphs::marked_face(flags)>=0 || button_glyphs::marked_shoulder(flags)>=0 ||
                               button_glyphs::marked_input(flags)>=0;
            const uint32_t sheet=ld32(quad+0x28);
            if (expect_keyboard_fallback) { assert(sheet>=base+0xD000 && sheet<=base+0xD700); continue; }
            if (!input || button_glyphs::marked_input(flags)==7) { assert(sheet==base+0xD000); continue; }
            keycap_sheets.push_back(sheet);
            assert(sheet != base+0xD000);
            assert(ldf32(quad+0x18)>=0 && ldf32(quad+0x1C)>=0);
            assert(ldf32(quad+0x20)<=1 && ldf32(quad+0x24)<=1);
            const bool atlas=ld32(sheet+0x14)==1024;
            assert(std::fabs(ldf32(quad+0x20)-ldf32(quad+0x18)-(atlas ? 1.f/16 : 1.f))<.0001);
            assert(std::fabs(ldf32(quad+0x24)-ldf32(quad+0x1C)-(atlas ? 1.f/17 : 1.f))<.0001);
            assert((ld8(quad+0x2F)&1)==0);
            assert((ld32(quad+0x10)&255)==(authored[0]&255));
            assert(ld8(sheet+0x0E)==0);
        }
        for (int i=0;i<4;++i) drawn_quad[i]=ldf32(c->r[4]+0xA4+4*i);
        drawn_sheet=ld32(c->r[4]+0xA4+0x28);
        keycap_u=ldf32(c->r[4]+0xA4+0x18); keycap_v=ldf32(c->r[4]+0xA4+0x1C);
        std::vector<uint32_t> batches;
        for (uint32_t i=0;i<ld16(c->r[4]+4);++i) {
            const uint32_t sheet=ld32(c->r[4]+0xA4+i*0x30+0x28);
            if (std::find(batches.begin(),batches.end(),sheet)==batches.end()) batches.push_back(sheet);
        }
        assert(batches.size()<=8); // native fixed-capacity batch table
        st32(c->r[4]+0xA0,batches.size());
        for (size_t i=0;i<batches.size();++i) st32(c->r[4]+0x20+i*0x10,batches[i]);
        st8(c->r[4]+6,1);
        return;
    }
    text_draws++;
    drawn_ink = ld32(c->r[4] + 0xA4 + 0x10);
    for (uint32_t i = 0; i < 4; i++) drawn_quad[i] = (float)ldf32(c->r[4] + 0xA4 + 4*i);
    drawn_sheet = ld32(c->r[4] + 0xA4 + 0x28);
    drawn_flags = ld8(c->r[4] + 0xA4 + 0x2F);
    bool uses_atlas = false;
    for (uint32_t i = 0; i < ld16(c->r[4] + 4); i++) {
        const uint32_t quad = c->r[4] + 0xA4 + 0x30 * i;
        const int face = button_glyphs::marked_face(ld8(quad + 0x2F));
        const int shoulder = button_glyphs::marked_shoulder(ld8(quad + 0x2F));
        const bool cstick = button_glyphs::marked_cstick(ld8(quad + 0x2F));
        const bool start = button_glyphs::marked_start(ld8(quad + 0x2F));
        const bool star = expect_shapes == 2 && button_glyphs::marked_input(ld8(quad + 0x2F)) == button_glyphs::kParryInput;
        for (uint32_t j = 0; j < 2; j++) {
            uint32_t want = expected_action>=4 ? shoulder_word_ink[j] :
                expect_tint && face >= 0 && !hud_letter ? button_glyphs::tint(authored[j], expected_buttons[face], expect_gc_palette) : authored[j];
            if (expected_action >= 0) {
                const auto look = input_map::prompt_style(input_map::current(), input_map::pad_family());
                assert(!(look.text_colours && look.face == input_map::FaceStyle::kGameCube));
                if (look.text_colours && expected_action<4) {
                    const int button=expected_buttons[expected_action];
                    const uint32_t rgb=look.face == input_map::FaceStyle::kXbox ? button_glyphs::colour(button, look.gamecube_colours)
                        : button_glyphs::kShapeColours[button];
                    want=authored[j]&255;
                    for (int shift=24;shift>0;shift-=8)
                        want|=(((authored[j]>>shift)&255)*((rgb>>shift)&255)/255)<<shift;
                }
            }
            // coloured shapes carry their own colour (white vertices); plain ones keep the letter's
            if (expect_shapes == 1 && face >= 0 && hud_letter && font_available) want |= 0xFFFFFF00;
            if (!(expect_shapes == 2 && (face >= 0 || (shoulder >= 0 && expect_names == 3)))) assert(ld32(quad + 0x10 + j * 4) == want);
            assert(ld8(quad + 0x13 + j * 4) == (authored[j] & 0xFF));  // fade alpha
        }
        // #141: the composed dialog label is an RGBA picture, like the game's own icons: neither the
        // quad (+0x2F bit 0) nor the sheet (+0x0E) may ask for the text-colour (coverage font) path.
        const bool shoulder_label = expect_names && font_available && shoulder >= 0;
        const bool shape = expect_shapes >= 0 && font_available && face >= 0;
        // A plain HUD shape and a HUD shoulder caption (#143) stay coverage glyphs, drawn through
        // the game's own letter colours (dark on the white shoulder plates) and its dimming.
        const bool coverage = (shape && hud_letter && expect_shapes == 0) ||
                              (shoulder_label && !expect_frame && expect_names != 3);
        assert((ld8(quad + 0x2F) & 1) == (coverage ? 1 : shoulder_label || shape || cstick || start || star ? 0 : (i & 1)));
        if (shoulder_label || shape || cstick || start || star) {
            // the composed atlas: an RGBA picture (#141), one layer, the style's cell
            const int row = cstick ? button_glyphs::gamecube_cstick_row()
                          : start ? button_glyphs::gamecube_start_row()
                          : star ? button_glyphs::gamecube_star_row(true)
                          : shape ? expect_shapes == 2 ? (expect_star ? button_glyphs::gamecube_star_row(expect_ring)
                                             : expect_ring ? button_glyphs::gamecube_ring_row() : button_glyphs::gamecube_row(face))
                                             : button_glyphs::shape_row(expected_buttons[face], expect_shapes == 1)
                          : expect_names == 3 ? (expect_shapes == 2 && !expect_frame && shoulder == 1 && !in_cluster_tree(text_box)
                                                     ? button_glyphs::gamecube_flat_z_row()  // a Z outside the cluster lies level
                                                     : button_glyphs::gamecube_shoulder_row(shoulder))
                          : expect_names == 2 ? button_glyphs::xbox_row(shoulder) : button_glyphs::numbered_row(shoulder);
            const bool kidney = shape && expect_shapes == 2 && hud_letter;
            // GameCube message text takes the text badges in column 1; the HUD keeps its pictures
            const bool frame = cstick || start ? true : star ? button_glyphs::kGameCubeBadgeColumn : shape ? (expect_shapes == 2 ? kidney : !hud_letter)
                             : expect_names == 3 ? !expect_frame
                             : expect_frame;
            const auto cell = button_glyphs::atlas_cell(row, frame);
            assert(ld8(quad + 0x2E) == 0);
            assert(ld32(quad + 0x28) == (coverage ? atlas + 0x100 : atlas));
            assert(ld8(atlas + 0x0E) == 0);
            if (coverage) {  // the twin: the same texture, marked as a coverage sheet
                assert(ld8(atlas + 0x100 + 0x0E) == 1);
                assert(!std::memcmp(mem::ptr(atlas + 0x110), mem::ptr(atlas + 0x10), 0x9C));
            }
            assert(ldf32(quad + 0x18) == cell.u0 && ldf32(quad + 0x1C) == cell.v0);
            assert(ldf32(quad + 0x20) == cell.u1 && ldf32(quad + 0x24) == cell.v1);
            uses_atlas = true;
        }
        if (shoulder_label) {
            if (!expect_frame) {
                assert(ldf32(quad) <= 68);  // fits the existing shoulder background
                assert(std::fabs(ldf32(quad + 8) + ldf32(quad)*0.5f - label_centre) < 0.001);
            }
        }
    }
    c->r[3] = 0xC002;
    st8(c->r[4] + 6, 1);  // original vertex generator marks this cache valid
    st32(c->r[4] + 0x0C, ld16(c->r[4] + 4)*4);
    st32(c->r[4] + 0xA0, 1);
    st32(c->r[4] + 0x20, uses_atlas ? atlas : base + 0xD000);
}

extern "C" void f_02874D54_orig(Cpu* c) {
    picture_draws++;
    if (expect_gamecube_picture_texture) {
        for (uint32_t i = 0; i < 4; ++i) assert((ld32(c->r[3] + 0xA8 + 4*i) & 255) == 0);
        return;
    }
    for (int pass = 0; pass < (yield_in_draw ? 2 : 1); pass++) {
        if (pass) std::this_thread::yield();
        for (uint32_t i = 0; i < 4; i++) {
            if (input_map::active_prompt_style().face == input_map::FaceStyle::kGameCube && picture_face >= 0) {
                assert((ld32(c->r[3] + 0xA8 + i * 4) & 255) == 0);
                continue;
            }
            uint32_t want = corners[i];
            if (expect_tint && picture_face >= 0) want = button_glyphs::tint(corners[i], expected_buttons[picture_face], expect_gc_palette);
            assert(ld32(c->r[3] + 0xA8 + i * 4) == want);
        }
    }
    c->r[3] = 0xC003;
}

// #326: a temporary change held by two threads at once. Whichever leaves last restores the game's
// value, a game write in between is kept, and other words (the text list's cache byte) are untouched.
void shared_patch_test() {
    constexpr uint32_t word = base + 0x9000, count = base + 0x9004, cache = base + 0x9006;
    auto doubled = [](uint32_t v) { return v * 2; };
    for (bool first_leaves_first : {true, false}) {
        st32(word, 21);
        std::vector<shared_patch::Held> a, b;
        shared_patch::hold(a, word, 4, doubled);
        assert(ld32(word) == 42 && shared_patch::authored(word) == 21);
        shared_patch::hold(b, word, 4, doubled);  // from the kept original: 42, not 84
        assert(ld32(word) == 42 && shared_patch::authored(word) == 21);
        shared_patch::release(first_leaves_first ? a : b);
        assert(ld32(word) == 42);  // still drawn by the other thread
        shared_patch::release(first_leaves_first ? b : a);
        assert(ld32(word) == 21);
    }
    // The game writes while a change is held: its value is the new original, and it stays.
    {
        st32(word, 21);
        std::vector<shared_patch::Held> a, b;
        shared_patch::hold(a, word, 4, doubled);
        st32(word, 50);
        assert(shared_patch::authored(word) == 50);
        shared_patch::hold(b, word, 4, doubled);
        assert(ld32(word) == 100);
        shared_patch::release(a);
        shared_patch::release(b);
        assert(ld32(word) == 50);
        shared_patch::hold(a, word, 4, doubled);
        st32(word, 7);
        shared_patch::release(a);
        assert(ld32(word) == 7);
    }
    // 16- and 8-bit words: the glyph count beside the game's cache byte.
    {
        st16(count, 5);
        st8(cache, 0);
        std::vector<shared_patch::Held> a;
        shared_patch::hold_value(a, count, 2, 1);
        assert(ld16(count) == 1 && shared_patch::authored(count, 2) == 5);
        st8(cache, 1);  // the vertex build marks its cache valid
        shared_patch::release(a);
        assert(ld16(count) == 5 && ld8(cache) == 1);
    }
}

// #326 end to end: two threads draw the same Xbox-tinted picture and calculate the same moved HUD
// cluster at once, as the item screen does in "play on GamePad" mode. Every draw must see exactly
// one tint, and nothing may stay behind: the plain save and restore made the tint permanent,
// darker each time, and could leave a face group moved for good.
void concurrent_draw_test() {
    layout(input_map::FaceLayout::kLabels);
    assert(expect_tint && expect_xbox);
    constexpr uint32_t slot = base + 0x9400;
    std::memset(mem::ptr(slot), 0, 0xC0);
    std::strcpy((char*)mem::ptr(slot + 0x80), "P_Y_00");
    picture_face = 3;
    for (uint32_t i = 0; i < 4; i++) st32(slot + 0xA8 + i * 4, corners[i]);
    aspect::set_mode(aspect::kOriginal);
    aspect::on_swap();
    build_cluster();
    calculate(true);
    std::array<Point, 4> drawn;
    std::array<std::array<uint32_t, 2>, 5> locals;
    for (int i = 0; i < 4; ++i) drawn[i] = position(face_panes[i]);
    for (int i = 0; i < 5; ++i) locals[i] = {ld32(groups[i] + 0x1C), ld32(groups[i] + 0x20)};
    const unsigned draws_before = picture_draws;
    yield_in_draw = true;
    auto work = [] {
        for (int n = 0; n < 4000; ++n) {
            Cpu c{};
            c.r[3] = slot;
            hook_02874D54(&c);  // the stub checks the colours it is drawn with
            calculate(true);
        }
    };
    std::thread main_pass(work), worker_pass(work);
    main_pass.join();
    worker_pass.join();
    yield_in_draw = false;
    assert(picture_draws == draws_before + 8000);
    for (uint32_t i = 0; i < 4; i++) assert(ld32(slot + 0xA8 + i * 4) == corners[i]);
    for (int i = 0; i < 5; ++i) assert(ld32(groups[i] + 0x1C) == locals[i][0] && ld32(groups[i] + 0x20) == locals[i][1]);
    calculate(true);
    for (int i = 0; i < 4; ++i) same_point(position(face_panes[i]), drawn[i]);
    layout(input_map::FaceLayout::kPosition);
}

// #355: full GC discs/shoulders replace native plates; #669: X, Y and Z stay below their item art.
void gamecube_hud_plate_test() {
    // the file select's Quit prompt: X and Y on an opaque disc, otherwise the HUD's picture
    for (int face = 0; face < 4; ++face) for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
        const uint32_t hud = button_glyphs::gamecube_icon(face,true,x,y);
        const uint32_t solid = button_glyphs::gamecube_icon(face,true,x,y,true,false,nullptr,1.f,true);
        if (face < 2 || hud == 0) assert(solid == hud);
        else if (std::hypot(x-31.5f,y-31.5f) < 25.f) assert((solid & 255) == 255);
    }
    assert(button_glyphs::gamecube_icon(2,true,12,24)==0x00000066u);
    assert(button_glyphs::gamecube_icon(2,true,12,24,true,false,nullptr,1.f,true)==0x2A2E35FFu);
    assert(button_glyphs::gamecube_shoulder_icon(1,32,32)==0xE3C8F2FF); // light Z ink on the tilted bar
    assert(button_glyphs::gamecube_shoulder_icon(1,40,40)==button_glyphs::kGameCubeZ); // purple bar

    set_options(input_map::FaceLayout::kPosition,input_map::Mapping::Prompts::kGameCube,
                input_map::Mapping::ShoulderNames::kAuto,true);
    for (const char* name : {"W_SetSeatA_00","P_SetSeatASpecial_00","P_R_00","P_ZR_00"}) {
        pane(picture,name,0,0); st8(picture+0x46,173);
        Cpu c{}; c.r[3]=picture;
        button_glyphs::draw_pane(&c,[](Cpu* c) { assert(ld8(c->r[3]+0x46)==0); });
        assert(ld8(picture+0x46)==173);
    }
    // A and B use complete 80px discs, not small letters inside the Wii U rim.
    for (int face=0;face<4;++face) {
        std::string name="P_"; name+="ABXY"[face]; name+="_00";
        pane(picture,name.c_str(),0,0); stf32(picture+0x3C,80); stf32(picture+0x40,80);
        name="T_";name+="ABXY"[face];name+="_00";
        pane(text_box,name.c_str(),0,0);st32(text_box+0x0C,picture);
        st32(text_box+0xFC,list);st32(text_box+0xA4,base+0xB000);st16(text_box+0xCE,1);
        st16(base+0xB000,"ABXY"[face]);st16(list+4,0);st8(list+6,0);st32(writer+0x2C,list);
        print("ABXY"[face]);stf32(first_quad,20);stf32(first_quad+4,40);
        hud_letter=true;
        Cpu c{};c.r[3]=text_box;button_glyphs::draw_text_box(&c,[](Cpu*) { draw(); });
        hud_letter=false;
        assert(drawn_quad[0]==80 && drawn_quad[1]==80 && drawn_sheet==atlas);
        assert(ldf32(first_quad)==20 && ldf32(first_quad+4)==40);
        // CommandA_00's floating hint: the letter sits beside its picture under a much larger
        // N_Center_01, and the disc still takes the picture's size, not the container's.
        constexpr uint32_t center=base+0x6000;
        pane(center,"N_Center_01",0,0); stf32(center+0x3C,196); stf32(center+0x40,101);
        child(center,picture); child(center,text_box);
        st32(text_box+0xFC,list);st32(text_box+0xA4,base+0xB000);st16(text_box+0xCE,1);
        st16(list+4,0);st8(list+6,0);print("ABXY"[face]);stf32(first_quad,20);stf32(first_quad+4,40);
        hud_letter=true;
        c=Cpu{};c.r[3]=text_box;button_glyphs::draw_text_box(&c,[](Cpu*) { draw(); });
        hud_letter=false;
        assert(drawn_quad[0]==80 && drawn_quad[1]==80 && drawn_sheet==atlas);
    }
    // #669: the X, Y and Z (R item) glyphs stay below their own item picture, in the game's tree
    // order, as the Wii U disc and the Xbox / PlayStation looks do. A's group is drawn first, under
    // the other buttons as on the GameCube; the ZR shoulder plate outside the item buttons is still
    // drawn above the rest of the cluster.
    // The CommandGuide tree as the game builds it: N_Y_00 > P_Y_00 > {T_Y_00, L_YItemIcon_00},
    // N_R_00 > P_R_00 > {T_R_00, L_RItemIcon_00}, W_SetSeatA_00 > P_A_00 > T_A_00, P_ZR_00 > T_ZR_00.
    constexpr uint32_t root=base+0x6000, ygroup=base+0x6800, ypic=base+0x7000,
                       ytext=base+0x7800, telescope=base+0x7A00, agroup=base+0x6200,
                       apic=base+0x7C00, atext=base+0x7E00, rgroup=base+0x8000, rplate=base+0x8200,
                       rtext=base+0x8400, ritem=base+0x8600, zrplate=base+0x8800, zrtext=base+0x8A00;
    pane(root,"N_All_00",0,0);
    const char* groups[]={"W_SetSeatA_00","P_B_00","N_X_00","N_Y_00"};
    pane(ygroup,"N_Y_00",0,0);child(root,ygroup);  // the game's child order: Y first, then R, B, A, X
    pane(rgroup,"N_R_00",0,0);child(root,rgroup);
    for (int i : {1,0,2}) { const uint32_t g=base+0x6200+i*0x200;pane(g,groups[i],0,0);child(root,g); }
    pane(zrplate,"P_ZR_00",0,0);child(root,zrplate);
    pane(ypic,"P_Y_00",0,0);child(ygroup,ypic);
    pane(ytext,"T_Y_00",0,0);child(ypic,ytext);
    st32(ytext+0xA4,base+0xB000);st16(base+0xB000,'Y');st16(ytext+0xCE,1);
    pane(telescope,"L_YItemIcon_00",0,0);child(ypic,telescope);
    pane(rplate,"P_R_00",0,0);child(rgroup,rplate);
    pane(rtext,"T_R_00",0,0);child(rplate,rtext);
    st32(rtext+0xA4,base+0x9A10);st16(base+0x9A10,'R');st16(rtext+0xCE,1);
    pane(ritem,"L_RItemIcon_00",0,0);child(rplate,ritem);
    pane(apic,"P_A_00",0,0);child(agroup,apic);
    pane(atext,"T_A_00",0,0);child(apic,atext);
    st32(atext+0xA4,base+0x9A20);st16(base+0x9A20,'A');st16(atext+0xCE,1);
    pane(zrtext,"T_ZR_00",0,0);child(zrplate,zrtext);
    st32(zrtext+0xA4,base+0x9A30);st16(base+0x9A30,'Z');st16(base+0x9A32,'R');st16(zrtext+0xCE,2);
    {
        // (keyboard keycaps stay above the item pictures: the keyboard R item check in main)
        drawn_panes.clear();Cpu tree{};tree.r[3]=root;tree.r[4]=0x1234;
        button_glyphs::draw_pane(&tree,draw_tree);
        for (const char* name : {"T_Y_00","T_R_00","T_A_00","T_ZR_00","L_YItemIcon_00","L_RItemIcon_00"})
            assert(std::count(drawn_panes.begin(),drawn_panes.end(),name)==1);
        assert(at("T_Y_00")<at("L_YItemIcon_00"));  // the item picture over its Y glyph
        assert(at("T_R_00")<at("L_RItemIcon_00"));  // ... and over the Z plate
        assert(at("L_YItemIcon_00")<at("N_R_00"));  // each in its own button's place in the tree
        for (const char* other : {"N_Y_00","N_R_00","P_B_00","N_X_00","P_ZR_00"}) assert(at("T_A_00")<at(other));
        for (const char* other : {"L_YItemIcon_00","L_RItemIcon_00","P_ZR_00","P_A_00","T_A_00"})
            assert(at("T_ZR_00")>at(other));
    }
    {
        // Only the buttons wait for A, wherever they are in the tree, the ZR plate included; another
        // pane a layout puts in front of A's group (a backdrop, say) stays under it.
        constexpr uint32_t backdrop=base+0x9C00;
        pane(root,"N_All_00",0,0); pane(backdrop,"P_Backdrop_00",0,0);
        for (uint32_t part : {backdrop,zrplate,ygroup,rgroup,base+0x6400,agroup,base+0x6600}) child(root,part);
        drawn_panes.clear();Cpu tree{};tree.r[3]=root;tree.r[4]=0x1234;
        st8(zrplate+0x46,173); plate_frame=-1;
        button_glyphs::draw_pane(&tree,draw_tree);
        assert(plate_frame==0 && ld8(zrplate+0x46)==173);  // the Wii U plate stays hidden behind the GameCube one
        assert(at("P_Backdrop_00")<at("W_SetSeatA_00"));
        for (const char* other : {"N_Y_00","N_R_00","P_B_00","N_X_00","P_ZR_00"}) assert(at("T_A_00")<at(other));
        assert(std::count(drawn_panes.begin(),drawn_panes.end(),"T_ZR_00")==1);
    }
    // A's ring goes wherever the cluster draws A, whatever the guide shows (as on the GameCube: the
    // full HUD, the menus' A + B pair, a lone A).
    stf32(apic+0x3C,80); stf32(apic+0x40,80);
    for (uint8_t buttons : {0x3F, 0x00, 3, 1}) {
        constexpr uint32_t guide = base + 0xC600;
        st32(guide + 4, 0x100EE5F8u); st8(guide + 0xDD, buttons);
        Cpu parts{}; parts.r[3] = guide;
        button_glyphs::calculate_parts(&parts, [](Cpu*) {
            Cpu g{}; g.r[3] = base + 0x6200;  // the cluster's A group
            button_glyphs::calculate_pane(&g, [](Cpu*) {});
        });
        st32(atext+0xFC,list); st32(writer+0x2C,list); st16(list+4,0); st8(list+6,0); print('A');
        stf32(first_quad,20); stf32(first_quad+4,40);
        hud_letter=true; expect_ring=true;
        Cpu c{}; c.r[3]=atext; button_glyphs::draw_text_box(&c,[](Cpu*) { draw(); });
        hud_letter=false; expect_ring=false;
        assert(drawn_sheet==atlas && std::fabs(drawn_quad[0] - 80*button_glyphs::kGameCubeRingScale) < 0.01f);
    }
    {
        // the cluster's parry A: the star over the ring, sized by the ordinary A, not its own larger picture
        constexpr uint32_t sgroup=base+0x9400, spic=base+0x9600, stext=base+0x9800;
        pane(sgroup,"P_SetSeatASpecial_00",0,0);child(root,sgroup);
        pane(spic,"P_ASpecial_00",0,0);stf32(spic+0x3C,104);stf32(spic+0x40,104);child(sgroup,spic);
        pane(stext,"T_A_01",0,0);child(spic,stext);
        st32(stext+0xA4,base+0x9A20);st16(stext+0xCE,1);
        st32(stext+0xFC,list); st32(writer+0x2C,list); st16(list+4,0); st8(list+6,0); print('A');
        stf32(first_quad,20); stf32(first_quad+4,40);
        hud_letter=true; expect_ring=true; expect_star=true;
        Cpu c{}; c.r[3]=stext; button_glyphs::draw_text_box(&c,[](Cpu*) { draw(); });
        hud_letter=false; expect_ring=false; expect_star=false;
        assert(drawn_sheet==atlas && std::fabs(drawn_quad[0] - 80*button_glyphs::kGameCubeRingScale*button_glyphs::kGameCubeStarScale) < 0.01f);
        // the floating prompt's parry A: the star alone, at its picture's size
        st32(spic+0x0C,0); st32(stext+0xFC,list); st16(list+4,0); st8(list+6,0); print('A');
        stf32(first_quad,20); stf32(first_quad+4,40);
        hud_letter=true; expect_star=true;
        c=Cpu{}; c.r[3]=stext; button_glyphs::draw_text_box(&c,[](Cpu*) { draw(); });
        hud_letter=false; expect_star=false;
        assert(drawn_sheet==atlas && drawn_quad[0]==104);
    }
    // Defend keeps the game's ink and blue ramp with GameCube prompts (as on the GameCube), whatever
    // Coloured face button text says, as with the original look.
    for (auto prompts : {input_map::Mapping::Prompts::kGameCube,input_map::Mapping::Prompts::kOriginal})
      for (bool colours : {false,true}) {
        auto mapping=input_map::Mapping::defaults();mapping.prompts=prompts;mapping.prompt_text_colours=colours;
        input_map::set_current(mapping,false);expect_current();
        pane(picture,"P_ZR_00",0,0);pane(text_box,"T_CommandZR_00",0,0);
        st32(text_box+0x0C,picture);st32(text_box+0xFC,list);st32(writer+0x2C,list);
        st16(list+4,0);st8(list+6,0);print('D');
        for (int j=0;j<2;++j)st32(first_quad+0x10+j*4,shoulder_word_ink[j]);
        // The actual draw consumes a live black/white material ramp even with cached vertices.
        const uint32_t material=base+0xA000;
        st32(text_box+0xF8,material);st32(material,0x0032E600);st32(material+4,0xFFFFFFFF);
        st32(text_box+0xE8,0x000000FF);st32(text_box+0xEC,0x00000042);
        expected_action=7;Cpu word{};word.r[3]=text_box;
        button_glyphs::draw_text_box(&word,[](Cpu*) { draw(); });expected_action=-1;
        word.r[3]=text_box;
        button_glyphs::draw_pane(&word,[](Cpu* c) {
            const uint32_t material=ld32(c->r[3]+0xF8);
            assert(ld32(material)==0x0032E600);
            assert(ld32(material+4)==0xFFFFFFFF);
            assert(ld32(c->r[3]+0xE8)==0x000000FF && ld32(c->r[3]+0xEC)==0x00000042);
        });
        assert(ld32(material)==0x0032E600 && ld32(material+4)==0xFFFFFFFF);
        assert(drawn_ink==shoulder_word_ink[0]);
        for (int j=0;j<2;++j)assert(ld32(first_quad+0x10+j*4)==shoulder_word_ink[j]);
      }
    st32(text_box+0x0C,0);std::memset(mem::ptr(text_box+0x80),0,24);
    layout(input_map::FaceLayout::kPosition);
}

// A never-restyled session (run before any restyled test latches marking): a full state from a restyled
// process brings cached texts whose batches bind that process's host-only sheets. Those are rebuilt;
// the session's own texts, and every text before a load, stay untouched.
void foreign_sheet_test() {
    static unsigned drawn = 0;
    const auto draw_box = [] {
        Cpu c{};c.r[3] = text_box;
        button_glyphs::draw_text_box(&c, [](Cpu*) { ++drawn; });
    };
    const auto cached = [](uint32_t sheet) {
        std::memset(mem::ptr(list), 0, 0xA4);
        st32(text_box + 0xFC, list);
        st8(list + 6, 1);  // valid cached vertices
        st32(list + 0xA0, 1);
        st32(list + 0x20, sheet);
    };
    const uint32_t foreign = mem::kHostStart + 0x43800, stock = base + 0xD000;
    cached(foreign); draw_box();
    assert(drawn == 1 && ld8(list + 6) == 1);  // no load yet: the stock path writes nothing
    button_glyphs::ss_reset();
    cached(stock); draw_box();
    assert(drawn == 2 && ld8(list + 6) == 1);
    cached(foreign); draw_box();
    assert(drawn == 3 && ld8(list + 6) == 0);  // the game rebuilds it from its own font
    st32(text_box + 0xFC, 0);
    std::memset(mem::ptr(list), 0, 0xA4);
}

int main() {
    use_test_user_folder("button_glyphs_test");
    {
        // y up: the Wii U's B below A and Y left of it; spaced in A radii (here 5)
        const auto gc = button_glyphs::gamecube_cluster({10,0},{0,-10},{0,0},5);
        assert(gc[0].x == 10 && gc[0].y == 0);          // A remains central-right
        assert(gc[1].x < gc[0].x && gc[1].y < gc[0].y); // B down-left
        assert(gc[2].x > gc[0].x);                      // X to the right
        assert(gc[3].y > gc[0].y);                      // Y above
        assert(gc[3].y - gc[0].y > 9.0f);               // about two A radii: room to separate Y from A
        // y down: the same arrangement
        const auto down = button_glyphs::gamecube_cluster({10,0},{0,10},{0,0},5);
        assert(down[1].x < 10 && down[1].y > 0 && down[2].x > 10 && down[3].y < 0);
        int face_area[4]{};  // A's solid disc outsizes B's and the X and Y beans
        for (int face=0; face<4; ++face) for (int py=0; py<64; ++py) for (int px=0; px<64; ++px)
            face_area[face] += (button_glyphs::gamecube_icon(face, false, px, py) & 255) == 255;
        assert(face_area[0] > face_area[1] && face_area[0] > face_area[2] && face_area[0] > face_area[3]);
        // Each bean lies on its disc's outer side: X's to the right, Y's above (their centroids)
        float x_sum=0, y_sum=0; int x_count=0, y_count=0;
        for (int py=0; py<64; ++py) for (int px=0; px<64; ++px) {
            if (button_glyphs::gamecube_icon(2,false,px,py,false) == button_glyphs::kGameCubeItem) { x_sum+=px; ++x_count; }
            if (button_glyphs::gamecube_icon(3,false,px,py,false) == button_glyphs::kGameCubeItem) { y_sum+=py; ++y_count; }
        }
        assert(x_count && y_count && x_sum/x_count > 38 && y_sum/y_count < 26);
        assert(button_glyphs::gamecube_icon(2,true,47,32) == button_glyphs::kGameCubeItem);  // a solid right lobe
        assert(button_glyphs::gamecube_icon(3,true,32,18) == button_glyphs::kGameCubeItem);  // a broad upper lobe
        // the concave sides face A, where the dark see-through disc shows
        assert(button_glyphs::gamecube_icon(3,false,32,40,false) == 0x00000066);
        assert(button_glyphs::gamecube_icon(2,false,18,32,false) == 0x00000066);
        // the white letters sit on the disc toward A: X on its left, Y below its bean
        assert(button_glyphs::gamecube_icon(2,true,22,36) == 0xFFFFFFFF && button_glyphs::gamecube_icon(2,false,22,36,false) == 0x00000066);
        assert(button_glyphs::gamecube_icon(3,true,36,47) == 0xFFFFFFFF && button_glyphs::gamecube_icon(3,false,36,47,false) == 0x00000066);
        // the cluster's A ring: see-through white with a brighter edge
        assert(button_glyphs::gamecube_icon(0,false,32,6,true,true) == 0xFFFFFF66 && button_glyphs::gamecube_icon(0,false,32,1,true,true) == 0xFFFFFF99);
        // the Z bar falls 45 degrees to the right, its letter along it
        assert(button_glyphs::gamecube_shoulder_icon(1,40,40) == button_glyphs::kGameCubeZ && (button_glyphs::gamecube_shoulder_icon(1,52,20) & 255) == 0);
        // the level Z outside the cluster: the bar reaches along x, not up the diagonal
        assert(button_glyphs::gamecube_shoulder_icon(1,47,34,nullptr,1.f,true) == button_glyphs::kGameCubeZ &&
               (button_glyphs::gamecube_shoulder_icon(1,44,52,nullptr,1.f,true) & 255) == 0);
        // the text badges: A's fill left of its letter, a black outline at its rim, and no shadow
        // beyond it (down and right or up and left); L and R round only their outer top corner
        using namespace button_glyphs;
        assert(gamecube_badge(kBadgeA,10,32) == kGameCubeBadgeColour[kBadgeA] && gamecube_badge(kBadgeA,7,32) == 0x000000FF);
        assert(gamecube_badge(kBadgeA,51,51) == 0 && gamecube_badge(kBadgeA,11,11) == 0);
        assert(gamecube_badge(kBadgeL,55,10) == 0x000000FF && gamecube_badge(kBadgeL,9,10) == 0);
        assert(gamecube_badge(kBadgeR,9,10) == 0x000000FF && gamecube_badge(kBadgeR,55,10) == 0);
        assert(gamecube_badge(kBadgeZ,12,33) == kGameCubeBadgeColour[kBadgeZ] && gamecube_badge(kBadgeCStick,12,33) == kGameCubeBadgeColour[kBadgeCStick]);
    }
#ifdef _WIN32
    auto memory = VirtualAlloc(mem::ptr(base), kArena, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
    auto memory = map_guest_region(base, kArena);
#endif
    assert(memory == mem::ptr(base));
    foreign_sheet_test();
    // Prompts/dialogue cached before 3D is enabled must still replay as flat
    // layout draws. Exercise the production scope hooks, including mode changes
    // between entry and exit; immediate mono must remain marker-free.
    aspect::set_mode(aspect::kOriginal);
    for (const char* name : {"P_A_00", "T_A_00", "W_Message_00", "PF_Pictograph_00"}) {
        std::strcpy(reinterpret_cast<char*>(mem::ptr(picture + 0x80)), name);
        Cpu scope{};scope.r[3] = picture;
        stereo::set_mode(stereo::Off);
        gx2::recording = false;gx2::layoutCommands.clear();
        site_0287714C(&scope);site_02877150(&scope);
        assert(gx2::layoutCommands.empty());
        gx2::recording = true;
        site_0287714C(&scope);
        stereo::set_mode(stereo::HalfSBS);
        site_02877150(&scope);
        assert(gx2::layoutCommands.size() == 2);
        assert(gx2::layoutCommands[0] == std::vector<uint32_t>({0,1,uint32_t(!std::strcmp(name,"PF_Pictograph_00"))}));
        assert(gx2::layoutCommands[1] == std::vector<uint32_t>({0,0}));
        // A later stereo replay consumes the markers recorded while mono.
        for (const auto& command : gx2::layoutCommands) {
            stereo::layout_draw(command[1] != 0);
            assert(stereo::layoutDrawDepth == command[1]);
        }
    }
    gx2::recording = false;gx2::layoutCommands.clear();stereo::set_mode(stereo::Off);
    std::memset(mem::ptr(picture),0,0x100);
#ifdef _WIN32
    auto globals = VirtualAlloc(mem::ptr(0x101F0000), 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#else
    auto globals = map_guest_region(0x101F0000, 0x10000);
#endif
    assert(globals == mem::ptr(0x101F0000));
    st32(GD(0x101F4A50),base+0xE000); st32(base+0xE010,base+0xE100);
    st32(base+0xE104,base+0xE200); st32(base+0xE108,base+0xF000);
    st32(base+0xE10C,base+0xF080); st32(base+0xE144,base+0x5000);
    st32(base+0xE200+0x8C,0x0286F7BC);
    const uint32_t texture = base+0xD010;
    st8(base+0xD00E,1);  // the HUD font's sheet header marks a coverage sheet (copied into the atlas, #141)
    st32(texture,5); st32(texture+4,32); st32(texture+8,32); st32(texture+12,2);
    st32(texture+0x10,1); st32(texture+0x14,1);
    st32(texture+0x20,16384); st32(texture+0x24,base+0x5000);
    st32(texture+0x30,1); st32(texture+0x3C,256);
    st32(texture+0x80,2); st32(texture+0x84,0x05050500);
    // Synthetic antialiased masks, deliberately unlike the old 5x7 fallback. Page zero is
    // blank, so composing visible captions also verifies the native glyph page is honoured.
    for (uint32_t i = 0; i < 4; i++) for (uint32_t y = 0; y < 9; y++) for (uint32_t x = 0; x < 6; x++)
        st8(base+0x5000+8192+(23+y)*256+i*8+x,
            x == 0 || x == (i+1)%6 || y == 8 ? 80+i*30+y*5 : 0);

    // Standard Xbox palette, verified independently of tint's implementation.
    assert(button_glyphs::tint(0xFFFFFFFF, 0) == 0x58BE36FF);
    assert(button_glyphs::tint(0xFFFFFFFF, 1) == 0xE34B49FF);
    assert(button_glyphs::tint(0xFFFFFFFF, 2) == 0x3B91E5FF);
    assert(button_glyphs::tint(0xFFFFFFFF, 3) == 0xEBC52EFF);
    assert(button_glyphs::tint(0x000000A0, 0) == 0x000000A0);
    // #584: the GameCube palette on the Xbox letters: the controller's green A, red B, grey X and Y
    assert(button_glyphs::tint(0xFFFFFFFF, 0, true) == 0x58BE36FF && button_glyphs::tint(0xFFFFFFFF, 1, true) == 0xE34B49FF);
    assert(button_glyphs::tint(0xFFFFFFFF, 2, true) == 0xA9ADB1FF && button_glyphs::tint(0xFFFFFFFF, 3, true) == 0xA9ADB1FF);
    assert(button_glyphs::tint(0x000000A0, 2, true) == 0x000000A0 && button_glyphs::colour(3, false) == 0xEBC52EFF);
    assert(button_glyphs::tint(0xFEDCBA00, -1) == 0xFEDCBA00);
    for (uint32_t code : {uint32_t('A'), uint32_t('B'), 0xE081u, 0x2665u, 0xE0030u})
        assert(button_glyphs::face_character(code) == -1);
    for (uint8_t flag : {uint8_t(0), uint8_t(1)}) {
        for (int face = 0; face < 4; face++) {
            auto tagged = button_glyphs::mark(flag, face);
            assert(button_glyphs::marked_face(tagged) == face);
            assert((tagged & 1) == flag);
        }
    }
    assert(button_glyphs::mark(0x40, 1) == 0x40);  // don't overwrite another mod's flags
    assert(button_glyphs::marked_face(0x40) == -1);
    assert(button_glyphs::cstick_character(0xE082) && !button_glyphs::cstick_character(0xE081));
    assert(button_glyphs::marked_cstick(button_glyphs::mark_cstick(0)));
    assert(button_glyphs::start_character('+') && !button_glyphs::start_character('A'));
    assert(button_glyphs::marked_start(button_glyphs::mark_start(0)));

    st32(writer + 0x2C, list);
    st32(text_box + 0xFC, list);
    st32(list, 8);
    layout(input_map::FaceLayout::kPosition);
    for (uint32_t face = 0; face < 4; face++) print(0xE000 + face);
    print(0xE081);  // left stick icon
    print('A');     // ordinary text containing a letter A, including keyboard instructions
    print(0x2665);  // heart picture
    assert(ld16(list + 4) == 7);
    // By label has never been on in this session: the printers must leave the game's flag
    // bytes exactly as the game wrote them (the game's own colour-font bit at most).
    for (uint32_t i = 0; i < 7; i++) {
        const uint8_t flags = ld8(first_quad + i * 0x30 + 0x2F);
        assert(flags == (i & 1));
        assert(button_glyphs::marked_face(flags) == -1);
    }
    // A stock vertex pass writes nothing to the quads either while the gate is closed.
    std::array<uint8_t, 7 * 0x30> untouched;
    std::memcpy(untouched.data(), mem::ptr(first_quad), untouched.size());
    Cpu stock_draw{}; stock_draw.r[4] = list; stock_draw.r[5] = base + 0x1800;
    st32(stock_draw.r[5], 0x121212A0);
    hook_028F7C7C(&stock_draw);
    assert(!std::memcmp(untouched.data(), mem::ptr(first_quad), untouched.size()));
    assert(ld8(list + 6) == 1);  // the game marks the generated vertices valid

    // Never-restyled CommandA sibling layout: the wrapper calls stock directly, without
    // marking or invalidating even a matching cached plain-letter prompt.
    constexpr uint32_t stock_hint = base + 0xC200, stock_root = base + 0xC000;
    pane(stock_root, "N_Center_01", 0, 0);
    pane(stock_hint, "T_A_00", 0, 0);
    pane(picture, "P_A_00", 0, 0);
    child(stock_root, picture); child(stock_root, stock_hint);
    st32(stock_hint + 0xFC, list); st32(stock_hint + 0xA4, base + 0xB000);
    st16(stock_hint + 0xCE, 1); st16(base + 0xB000, 'A');
    std::array<uint8_t, 0x200> stock_list;
    std::memcpy(stock_list.data(), mem::ptr(list), stock_list.size());
    Cpu hint_draw{}; hint_draw.r[3] = stock_hint;
    button_glyphs::draw_text_box(&hint_draw, [](Cpu* c) { assert(c->r[3] == base + 0xC200); c->r[3] = 0x1234; });
    assert(hint_draw.r[3] == 0x1234);
    assert(!std::memcmp(stock_list.data(), mem::ptr(list), stock_list.size()));
    // With Original prompts, Coloured face button text off changes nothing: the gate stays
    // closed, so a printed button is not marked and the guides run the stock matrix pass.
    auto text_off = input_map::Mapping::defaults();
    text_off.prompts = input_map::Mapping::Prompts::kOriginal;
    text_off.prompt_text_colours = false;
    input_map::set_current(text_off, false); expect_current();
    const uint16_t printed = ld16(list + 4);
    print(0xE001);
    assert(ld16(list + 4) == printed + 1);
    assert(button_glyphs::marked_face(ld8(first_quad + printed * 0x30 + 0x2F)) == -1);
    st16(list + 4, printed);
    stock_guide_test();

    // Selecting by label for the first time rebuilds each cached text box once: no markers
    // exist yet, so the game re-runs Print and the rebuilt quads are styled like any later
    // switch. Simulate that rebuild, then keep the marked stock for the switch checks below.
    layout(input_map::FaceLayout::kLabels);
    button_glyphs::prepare_text_box(text_box);
    assert(ld8(list + 6) == 0);
    st16(list + 4, 0);
    for (uint32_t face = 0; face < 4; face++) print(0xE000 + face);
    print(0xE081);
    print('A');
    print(0x2665);
    for (uint32_t i = 0; i < 4; i++)
        assert(button_glyphs::marked_face(ld8(first_quad + i * 0x30 + 0x2F)) == int(i));
    std::array<uint8_t, 7 * 0x30> stock;
    std::memcpy(stock.data(), mem::ptr(first_quad), stock.size());

    // No new Print calls: switching styles must also change an already-visible cached dialog.
    for (auto mode : {input_map::FaceLayout::kPosition, input_map::FaceLayout::kLabels,
                     input_map::FaceLayout::kPosition, input_map::FaceLayout::kLabels,
                     input_map::FaceLayout::kCustom}) {
        layout(mode);
        const unsigned before = prints;
        const unsigned draws = text_draws;
        draw();
        assert(prints == before);
        assert(text_draws == draws + 1);
        unchanged_quads(stock);
        // A same-style mapping generation or another frame must reuse the clean vertex cache.
        layout(mode);
        draw();
        assert(text_draws == draws + 1);
    }

    // Saved/restored cached quads retain identity, without any host-side address registry.
    layout(input_map::FaceLayout::kLabels);
    draw();
    std::array<uint8_t, 7 * 0x30> saved_xbox;
    std::memcpy(saved_xbox.data(), mem::ptr(first_quad), saved_xbox.size());
    layout(input_map::FaceLayout::kPosition);
    draw();
    assert(ld8(list + 6) == 1);
    std::memset(mem::ptr(first_quad), 0, stock.size());
    std::memcpy(mem::ptr(first_quad), saved_xbox.data(), saved_xbox.size());
    // The restored vertices are Xbox-coloured but the current choice is by position.
    const unsigned draws = text_draws;
    draw();
    assert(text_draws == draws + 1);
    assert(!std::memcmp(stock.data(), mem::ptr(first_quad), stock.size()));

    // Full list does not accidentally mark the previous quad; reuse clears old markers.
    st32(list, 7);
    print(0xE000);
    assert(!std::memcmp(stock.data(), mem::ptr(first_quad), stock.size()));
    st16(list + 4, 0);
    st8(list + 6, 0);
    print('A');
    assert(button_glyphs::marked_face(ld8(first_quad + 0x2F)) == -1);
    draw();
    st32(writer + 0x2C, 0);
    print(0xE000);  // a writer with no display list
    st32(text_box + 0xFC, 0);
    button_glyphs::prepare_text_box(text_box);

    for (auto name : {"P_A_00", "P_B_00", "P_X_00", "P_Y_00", "P_ASpecial_00", "P_ZR_00",
                      "P_R_00", "P_XGlow_00", "T_A_00", "P_A_000", "P_Unrelated_00"}) {
        std::memset(mem::ptr(picture), 0, 0xC0);
        std::strcpy((char*)mem::ptr(picture + 0x80), name);
        picture_face = button_glyphs::face_picture(name);
        for (uint32_t i = 0; i < 4; i++) st32(picture + 0xA8 + i * 4, corners[i]);
        std::array<uint8_t, 0xC0> stock_picture;
        std::memcpy(stock_picture.data(), mem::ptr(picture), stock_picture.size());
        for (auto mode : {input_map::FaceLayout::kPosition, input_map::FaceLayout::kLabels,
                         input_map::FaceLayout::kPosition, input_map::FaceLayout::kCustom}) {
            layout(mode);
            Cpu c{};
            c.r[3] = picture;
            hook_02874D54(&c);
            assert(c.r[3] == 0xC003);
            assert(!std::memcmp(stock_picture.data(), mem::ptr(picture), stock_picture.size()));
        }
    }

    positions_test();
    draw_order_test();
    shoulders_test();
    font_fallback_test();
    automatic_test();
    gamecube_picture_test();
    gamecube_hud_plate_test();
    options_test();
    active_controller_test();
    shoulder_colour_source_test();
    // Position and all 24 custom permutations: letters, colours and shapes share one identity.
    std::array<int, 4> permutation = {0, 1, 2, 3};
    do {
        for (auto appearance : {input_map::Mapping::Prompts::kXbox, input_map::Mapping::Prompts::kPlayStation, input_map::Mapping::Prompts::kNintendo,
                                input_map::Mapping::Prompts::kGameCube, input_map::Mapping::Prompts::kOriginal}) {
            auto mapping = input_map::Mapping::defaults();
            for (int i = 0; i < 4; ++i) mapping.pad[input_map::kA+i] = input_map::kPadA + permutation[i];
            mapping.prompts = appearance;
            input_map::set_current(mapping, false);
            expect_current();
            std::memset(mem::ptr(text_box + 0x80), 0, 24);
            st32(text_box + 0xFC, list); st32(writer + 0x2C, list);
            st32(list, 8); st16(list + 4, 0); st8(list + 6, 0);
            for (int face = 0; face < 4; ++face) print(0xE000 + face);
            reenter_build = true;
            draw();
            reenter_build = false;
            for (int face = 0; face < 4; ++face) {
                picture_face = face;
                constexpr const char* names[] = {"P_A_00", "P_B_00", "P_X_00", "P_Y_00"};
                std::strcpy((char*)mem::ptr(picture + 0x80), names[face]);
                for (int corner = 0; corner < 4; ++corner) st32(picture + 0xA8 + 4*corner, corners[corner]);
                Cpu c{}; c.r[3] = picture; hook_02874D54(&c);
                for (int corner = 0; corner < 4; ++corner) assert(ld32(picture + 0xA8 + 4*corner) == corners[corner]);
            }
        }
    } while (std::next_permutation(permutation.begin(), permutation.end()));
    // Action words follow every face permutation even when icon colours are disabled.
    do {
        for (auto appearance : {input_map::Mapping::Prompts::kXbox, input_map::Mapping::Prompts::kPlayStation, input_map::Mapping::Prompts::kNintendo,
                                input_map::Mapping::Prompts::kGameCube, input_map::Mapping::Prompts::kOriginal})
            for (auto colours : {input_map::Mapping::FaceColours::kXbox, input_map::Mapping::FaceColours::kOff,
                                 input_map::Mapping::FaceColours::kGameCube}) for (bool text_colours : {true, false})
            for (int face = 0; face < 4; ++face) {
                auto mapping = input_map::Mapping::defaults(); mapping.prompts = appearance;
                mapping.face_colours = colours;
                mapping.prompt_text_colours = text_colours;
                for (int i = 0; i < 4; ++i) mapping.pad[input_map::kA+i] = input_map::kPadA + permutation[i];
                input_map::set_current(mapping, false); expect_current();
                constexpr const char* pictures[] = {"P_A_00", "P_B_00", "P_X_00", "P_Y_00"};
                constexpr const char* letters[] = {"T_A_00", "T_B_00", "T_X_00", "T_Y_00"};
                constexpr const char* words[] = {"T_CommandA_00", "T_CommandB_00", "T_CommandX_00", "T_CommandY_00"};
                pane(picture, pictures[face], 0, 0); child(picture, text_box);
                st32(text_box + 0xA4, base + 0xB000); st16(text_box + 0xCE, 1);
                st16(base + 0xB000, "ABXY"[face]);
                for (bool word : {false, true}) {
                    std::strcpy((char*)mem::ptr(text_box + 0x80), word ? words[face] : letters[face]);
                    expected_action = word ? face : -1; hud_letter = !word;
                    const bool letters_look = appearance == input_map::Mapping::Prompts::kXbox ||
                                              appearance == input_map::Mapping::Prompts::kNintendo;
                    expected_plain = !word && letters_look
                        ? "ABXY"[expected_buttons[face]] : -1;
                    st16(list + 4, 0); st8(list + 6, 0);
                    Cpu c{}; c.r[3] = text_box;
                    reenter_build = true;
                    button_glyphs::draw_text_box(&c, [](Cpu*) {
                        print(expected_action >= 0 ? 'R' : ld16(base + 0xB000)); draw();
                    });
                    reenter_build = false;
                    if (word) {
                        constexpr uint32_t xbox[] = {0x58BE36FF, 0xE34B49FF, 0x3B91E5FF, 0xEBC52EFF};
                        constexpr uint32_t ps[] = {0x3C7DD9FF, 0xD9413CFF, 0xD05FB0FF, 0x2AA67DFF};
                        constexpr uint32_t gc[] = {0x58BE36FF, 0xE34B49FF, 0xA9ADB1FF, 0xA9ADB1FF};
                        // Off, or with Original or GameCube prompts, the words keep the game's own colours.
                        const bool restyled = letters_look ||
                                              appearance == input_map::Mapping::Prompts::kPlayStation;
                        const uint32_t want = !text_colours || !restyled ? authored[0]
                            // #584: the Xbox letters in the GameCube palette with Face button colours: GameCube
                            // (the Nintendo look: the colour of the letter it shows)
                            : letters_look
                                ? (colours == input_map::Mapping::FaceColours::kGameCube ? gc : xbox)[expected_buttons[face]]
                            : ps[permutation[face]];
                        assert(drawn_ink == want);
                        // A text-only setting change rebuilds cached vertices immediately, except with
                        // Original and GameCube prompts, where it changes nothing.
                        mapping.prompt_text_colours = !text_colours;
                        input_map::set_current(mapping, false); expect_current();
                        const unsigned before = text_draws;
                        button_glyphs::draw_text_box(&c, [](Cpu*) { draw(); });
                        assert(text_draws == before + (restyled ? 1 : 0));
                        button_glyphs::draw_text_box(&c, [](Cpu*) { draw(); });
                        assert(text_draws == before + (restyled ? 1 : 0));
                        mapping.prompt_text_colours = text_colours;
                        input_map::set_current(mapping, false); expect_current();
                    }
                    assert(ld32(first_quad + 0x10) == authored[0] && ld32(first_quad + 0x14) == authored[1]);
                    expected_action = expected_plain = -1; hud_letter = false;
                }
            }
    } while (std::next_permutation(permutation.begin(), permutation.end()));

    {
        auto mapping=input_map::Mapping::defaults();
        mapping.prompts=input_map::Mapping::Prompts::kKeyboard;
        mapping.keys[input_map::kA]={input_map::key_from_id("Tab"),input_map::kNoKey};
        input_map::set_current(mapping,false);
        missing_keyboard_glyph=true;
        st32(writer+0x2C,list); st32(list,8); st16(list+4,0); st8(list+6,0);
        print(0xE000);
        const auto stock_sheet=ld32(first_quad+0x28);
        Cpu c{}; c.r[4]=list;
        hook_028F7C7C(&c);
        const auto tab=drawn_sheet;
        const auto tab_u=keycap_u, tab_v=keycap_v;
        assert(tab && ld32(first_quad+0x28)==stock_sheet);
        assert(missing_caption_logs==1); // one failed caption is reported without disabling Tab/A
        const uint32_t image=ld32(tab+0x34);
        const int q=input_map::key_from_id("Q");
        const uint32_t centre=image+(((q/16)*64+32)*1024+(q%16)*64+32)*4;
        assert(ld8(centre)==36 && ld8(centre+3)==255); // visible crossed fallback without '?'

        std::strcpy(reinterpret_cast<char*>(mem::ptr(picture+0x80)),"W_SetSeatA_00");
        st8(picture+0x46,173);
        Cpu window{}; window.r[3]=picture;
        button_glyphs::draw_pane(&window,[](Cpu* c) { assert(ld8(c->r[3]+0x46)==0); });
        assert(ld8(picture+0x46)==173);
        std::strcpy(reinterpret_cast<char*>(mem::ptr(picture+0x80)),"P_SetSeatASpecial_00");
        button_glyphs::draw_pane(&window,[](Cpu* c) { assert(ld8(c->r[3]+0x46)==0); });
        assert(ld8(picture+0x46)==173);

        // TV's R item picture follows its letter in the native tree. Keyboard
        // prompts must be replayed after that picture, with the original DrawInfo.
        constexpr uint32_t root=base+0x6000, plate=base+0x7A00, rtext=base+0x7C00, leaf=base+0x7E00;
        pane(root,"N_All_00",0,0);
        const char* required[]={"W_SetSeatA_00","P_B_00","N_X_00","N_Y_00"};
        for (int i=0;i<4;++i) { pane(base+0x6200+i*0x200,required[i],0,0); child(root,base+0x6200+i*0x200); }
        pane(plate,"P_R_00",0,0); child(root,plate);
        pane(rtext,"T_R_00",0,0); child(plate,rtext);
        st32(rtext+0xA4,base+0x9000); st16(base+0x9000,'R'); st16(rtext+0xCE,1);
        pane(leaf,"P_ItemR_00",0,0); child(plate,leaf);
        Cpu tree{}; tree.r[3]=root; tree.r[4]=0x1234;
        drawn_panes.clear(); button_glyphs::draw_pane(&tree,draw_tree);
        assert(at("T_R_00")>at("P_ItemR_00"));
        assert(std::count(drawn_panes.begin(),drawn_panes.end(),"T_R_00")==1);
        st32(rtext+0xFC,list);
        const float authored_y=ldf32(first_quad+0x0C), authored_h=ldf32(first_quad+4);
        tree.r[3]=rtext;
        button_glyphs::draw_text_box(&tree,[](Cpu* c) { c->r[4]=list; hook_028F7C7C(c); });
        assert(std::fabs(drawn_quad[3]-(authored_y+authored_h*.45f))<.0001);
        assert(std::fabs(drawn_quad[2]-(ldf32(first_quad+8)+(ldf32(first_quad)-authored_h*1.5f)*.5f+authored_h*1.5f))<.0001);
        assert(ldf32(first_quad+0x0C)==authored_y); // layout/source quads are restored
        st32(plate+0x0C,0); // same letter in an item-menu slot has no TV offset
        button_glyphs::draw_text_box(&tree,[](Cpu* c) { c->r[4]=list; hook_028F7C7C(c); });
        assert(drawn_quad[3]==authored_y);
        st32(plate+0x0C,root);
        for (int face=2;face<4;++face) {
            const char letter="ABXY"[face];
            std::string boxName=std::string("T_")+letter+"_00", plateName=std::string("P_")+letter+"_00";
            std::strcpy(reinterpret_cast<char*>(mem::ptr(rtext+0x80)),boxName.c_str());
            std::strcpy(reinterpret_cast<char*>(mem::ptr(plate+0x80)),plateName.c_str());
            st16(base+0x9000,letter);
            button_glyphs::draw_text_box(&tree,[](Cpu* c) { c->r[4]=list; hook_028F7C7C(c); });
            assert(drawn_quad[3]==authored_y);
            assert(std::fabs(drawn_quad[2]-(ldf32(first_quad+8)+(ldf32(first_quad)-authored_h*1.5f)*.5f-authored_h*1.5f))<.0001);
        }


        mapping.keys[input_map::kA]={input_map::kMouse1,input_map::kNoKey};
        input_map::set_current(mapping,false);
        c.r[4]=list; hook_028F7C7C(&c);
        assert(drawn_sheet==tab); // all individual keys share one native batch
        assert(keycap_u!=tab_u || keycap_v!=tab_v);
        mapping.keys[input_map::kA]={input_map::key_from_id("Tab"),input_map::kNoKey};
        input_map::set_current(mapping,false);
        c.r[4]=list; hook_028F7C7C(&c);
        assert(drawn_sheet==tab && keycap_u==tab_u && keycap_v==tab_v); // immutable cell reused after rebinding
        assert(ld32(first_quad+0x28)==stock_sheet);
        // #731: Automatic with the keyboard / mouse in use draws the same keycaps, and a controller press
        // takes them back (the explicit Keyboard / mouse choice ignores the device)
        mapping.prompts=input_map::Mapping::Prompts::kAuto;
        input_map::set_current(mapping,false);
        input_map::set_input_device_for_test(input_map::InputDevice::kKeyboardMouse);
        assert(input_map::active_prompt_style().face==input_map::FaceStyle::kKeyboard);
        c.r[4]=list; hook_028F7C7C(&c);
        assert(drawn_sheet==tab && keycap_u==tab_u && keycap_v==tab_v);
        assert(ld32(first_quad+0x28)==stock_sheet);
        {
            input::PadState pad, none;
            pad.buttons=input::kA;
            input_map::set_input_device_for_test(input_map::InputDevice::kNone);
            input_map::note_device_input(none,pad);
            assert(input_map::input_device()==input_map::InputDevice::kController);
            assert(input_map::active_prompt_style().face!=input_map::FaceStyle::kKeyboard);
            mapping.prompts=input_map::Mapping::Prompts::kKeyboard;
            input_map::set_current(mapping,false);
            assert(input_map::active_prompt_style().face==input_map::FaceStyle::kKeyboard);
        }
        input_map::set_input_device_for_test(input_map::InputDevice::kNone);
        st32(list,24); st16(list+4,0);
        for (int i=0;i<int(std::size(button_glyphs::kInputCharacters));++i) {
            print(button_glyphs::kInputCharacters[i]);
            assert(button_glyphs::marked_input(ld8(first_quad+i*0x30+0x2F))==i);
            for (uint8_t flags : {uint8_t(0),uint8_t(1)}) {
                const auto marker=button_glyphs::mark_input(flags,i);
                assert(button_glyphs::marked_input(button_glyphs::rendered(marker,true))==i);
                assert(button_glyphs::marked_input(button_glyphs::rendered(marker,false))==i);
                assert(button_glyphs::marked_face(marker)==-1 && button_glyphs::marked_shoulder(marker)==-1);
            }
        }
        print('+'); print(0x2665); print(0xE090); // ordinary text, heart and directional artwork
        c.r[4]=list; hook_028F7C7C(&c);
        assert(keycap_sheets.size()==std::size(button_glyphs::kInputCharacters)-1);
        auto unique=keycap_sheets;
        std::sort(unique.begin(),unique.end()); unique.erase(std::unique(unique.begin(),unique.end()),unique.end());
        assert(unique.size()==4); // nineteen icons need only one key atlas and three directional diagrams
        std::strcpy(reinterpret_cast<char*>(mem::ptr(text_box+0x80)),"Dialogue");
        st32(text_box+0x0C,0); st32(text_box+0xFC,list);
        button_glyphs::prepare_text_box(text_box,&c);
        c.r[4]=list; hook_028F7C7C(&c);
        button_glyphs::prepare_text_box(text_box,&c);
        assert(ld8(list+6)==1); // reuse live atlas batches
        st32(list+0xA0,1); st32(list+0x20,base+0xD000);
        button_glyphs::prepare_text_box(text_box,&c);
        assert(ld8(list+6)==0); // stale host pointers from a restored state must rebuild

        assert(keycap_sheets[7]!=keycap_sheets[8]); // left/right labelled sticks have distinct bindings
        const uint32_t leftSheet=keycap_sheets[7];
        const uint32_t groupImage=ld32(leftSheet+0x34);
        assert(ld8(groupImage+(32*64+32)*4+3)==0); // keep the cross centre empty
        assert(ld8(groupImage+(11*64+32)*4+3)!=0); // visible upper keycap
        assert(button_glyphs::input_character('+')==-1);

        const uint32_t before_allocations=allocated_bytes;
        const unsigned before_invalidates=diagram_invalidates;
        for (int key=0;key<input_map::kInputCount;++key) {
            mapping.keys[input_map::kLUp]={key,input_map::kNoKey};
            input_map::set_current(mapping,false);
            c.r[4]=list; hook_028F7C7C(&c);
            assert(keycap_sheets[7]==leftSheet);
        }
        assert(allocated_bytes==before_allocations); // no 16 KiB allocation per distinct rebind
        assert(diagram_invalidates>before_invalidates && diagram_drains==diagram_invalidates);
        assert(missing_caption_logs==1); // the failed glyph is not retried/reported every draw

        // Eight native sheets fit; adding the keyboard atlas would need nine. Cache
        // the authored fallback, and still reject a binding change or foreign batch.
        st32(list,24); st16(list+4,0); st8(list+6,0);
        print(0xE000);
        for (int i=0;i<8;++i) {
            print('x');
            st32(first_quad+(i+1)*0x30+0x28,base+0xD000+i*0x100);
        }
        expect_keyboard_fallback=true;
        button_glyphs::prepare_text_box(text_box,&c);
        c.r[4]=list; hook_028F7C7C(&c);
        for (int frame=0;frame<20;++frame) {
            button_glyphs::prepare_text_box(text_box,&c);
            assert(ld8(list+6)==1);
        }
        mapping.keys[input_map::kA]={input_map::kMouse2,input_map::kNoKey};
        input_map::set_current(mapping,false);
        button_glyphs::prepare_text_box(text_box,&c);
        assert(ld8(list+6)==0);
        c.r[4]=list; hook_028F7C7C(&c);
        st32(list+0x20,base+0xD800);
        button_glyphs::prepare_text_box(text_box,&c);
        assert(ld8(list+6)==0);
        expect_keyboard_fallback=false;
        missing_keyboard_glyph=false;
        mapping.prompts=input_map::Mapping::Prompts::kOriginal;
        input_map::set_current(mapping,false);
    }
    gamecube_start_test();
    gamecube_parry_text_test();
    shared_patch_test();
    concurrent_draw_test();

#ifdef _WIN32
    VirtualFree(memory, 0, MEM_RELEASE);
    VirtualFree(globals, 0, MEM_RELEASE);
#else
    munmap(memory, kArena);
    munmap(globals, 0x10000);
#endif
    std::printf("button_glyphs_test: passed (%u prints, %u cached text draws, %u HUD draws)\n", prints, text_draws, picture_draws.load());
}

namespace guestmods::maphud { bool hide_pane(uint32_t) { return false; } }  // map/HUD bridge (mods/map_hud.cpp)
