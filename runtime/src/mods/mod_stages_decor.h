// SPDX-License-Identifier: MPL-2.0
// Mod stages: the game's decorative props and ambient effects a stage's rooms may hold (docs/mod-stages.md,
// "Decorations and ambient effects"). Two kinds, each with variants, as the trees: "decoration" (statues, flags,
// furniture, crates, jars, ice) and "ambient" (snow, dust motes, fireflies). Every
// variant is a game actor that works on its own: no event, no switch, no path, no parent; each loads its own object
// archive. The parameter words are decoded from the decomp (wwhd_src d/actor, file named per row) and match the words
// Nintendo's own rooms use where they place the actor. Pure code, unit-tested in runtime/tools/mod_stages_test.cpp.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

namespace mod_stages {

struct DecorVariant {
    const char* kind;     // "decoration" or "ambient"
    const char* variant;  // the manifest's name
    const char* name;     // the game's stage actor name
    uint32_t params;
    uint16_t angle_x, angle_z;
    double scale_min, scale_max;  // "scale" range; 0, 0: the actor has no size of its own (or its collision would not follow)
    const char* collision;        // "solid" (Link stands on it / walks into it), "body" (a cylinder: Link bumps into it), "none"
    const char* label;
    const char* help;
    double scale_default = 1;     // the size without "scale" (the knight statue: the game's is 9 m tall)
    bool push = false;            // a push block (d_a_obj_movebox): "scale" or "width_m" / "height_m" size it (below)
};

// clang-format off
inline constexpr DecorVariant kDecorVariants[] = {
    // ---- statues and stone
    {"decoration", "knight_statue", "zouK", 0x0000000Fu, 0, 0x00FF, 0.2, 1.0, "none", "Knight statue",
     "Hyrule Castle's knight statue on its brick plinth (d_a_obj_zouK, arg0 15: the model only; arg0 0 brings the castle's collision at the castle's own place). No collision: stand it in a niche or behind a rail. At scale 1 it is the castle's, about 9 m tall; without \"scale\" it is 0.5.", 0.5},
    {"decoration", "stone_tablet", "Esekh", 0x0000FF00u, 0, 0x00FF, 0, 0, "solid", "Stone tablet",
     "The stone tablet of the islands (d_a_obj_monument, type 0, no switch)."},
    {"decoration", "pedestal", "Hdai1", 0x000000FFu, 0, 0x00FF, 0, 0, "solid", "Pedestal",
     "The Tower of the Gods' statue pedestal (d_a_pedestal, type 0xFF: it never sinks or rises)."},
    {"decoration", "pillar", "Hcbh", 0x001FFFFFu, 0, 0x0000, 0, 0, "solid", "Stone pillar (breakable)",
     "The Tower of the Gods' stone pillar (d_a_obj_hcbh, no item, no switch). It topples and breaks when a bomb or the hammer hits it, as the game's."},
    // ---- cloth
    {"decoration", "tapestry", "Mcrtn", 0x0000FFFFu, 0, 0x00FF, 0.5, 2.0, "solid", "Tapestry (burnable)",
     "A hanging cloth tapestry (d_a_obj_tapestry, no switch, no event): it sways in the wind and burns away with fire (a fire arrow, a burning stick). Its collision follows its size."},
    {"decoration", "pennant", "TrFlag", 0x00000000u, 0, 0x00FF, 0.5, 2.0, "body", "Red pennant",
     "The small red flag on a pole (d_a_tori_flag: the flight platform's): it flutters in the wind."},
    // ---- furniture
    {"decoration", "table", "Otble", 0x00000000u, 0, 0x0000, 0, 0, "solid", "Small table",
     "A small brown wooden table (d_a_obj_otble, variant 0); it drops onto the floor below it."},
    {"decoration", "long_table", "OtbleL", 0x00000001u, 0, 0x0000, 0, 0, "solid", "Long table",
     "A long brown wooden table (d_a_obj_otble, variant 1); it drops onto the floor below it."},
    {"decoration", "fence", "Ksaku", 0x00FFFF00u, 0, 0x00FF, 0.5, 2.0, "solid", "Wooden barricade (breakable)",
     "The brown wooden barricade (d_a_saku, one tier, no switches): a sword cuts it, fire burns it. Its collision follows its size."},
    {"decoration", "fence_tall", "Ksaku", 0x00FFFF01u, 0, 0x00FF, 0.5, 2.0, "solid", "Tall wooden barricade (breakable)",
     "The wooden barricade with two tiers (d_a_saku)."},
    // ---- boxes (pushed or pulled like the game's; movebox bit 31: no buoy). Each is a 1.5 m cube the game pushes 75 cm a
    // step; "scale" (or "width_m" and "height_m") sizes the block, its collision, its push step and its height together
    // (the port's sized push blocks, mod_stages.cpp; the game's own size without them)
    {"decoration", "crate", "Kkiba", 0x807FFF3Fu, 0, 0xFFFF, 0.4, 2.0, "solid", "Wooden crate (breakable)",
     "The wooden crate (d_a_obj_movebox type 0, no item, no switch, no buoy): Link pushes and pulls it; a bomb breaks it.", 1, true},
    {"decoration", "black_block", "osiBLK0", 0x817FFF3Fu, 0, 0xFFFF, 0.4, 2.0, "solid", "Black stone block",
     "The black push block of Dragon Roost (d_a_obj_movebox type 1): Link pushes and pulls it.", 1, true},
    {"decoration", "golden_box", "Hbox2", 0x857FFF3Fu, 0, 0xFFFF, 0.4, 2.0, "solid", "Golden block",
     "The Tower of the Gods' golden block (d_a_obj_movebox type 5, Nintendo's word): Link pushes and pulls it.", 1, true},
    {"decoration", "mossy_block", "Ecube", 0x8C7FFF3Fu, 0, 0xFFFF, 0.4, 2.0, "solid", "Mossy stone block",
     "The mossy carved stone block (d_a_obj_movebox type 12, archive Ecube): Link pushes and pulls it. Its texture is two "
     "halves: the left the four sides, the right the top (and bottom), so a picture can give it a top of its own.", 1, true},
    // ---- things Link lifts (d_a_tsubo: type in bits 24-27, as the pots; no item)
    {"decoration", "water_jar", "Kmtub", 0x727FFF3Fu, 0, 0x00FF, 0, 0, "body", "Water jar",
     "Dragon Roost's water jar (d_a_tsubo type 2): Link lifts and throws it; it breaks."},
    {"decoration", "barrel", "Ktaru", 0x737FFF3Fu, 0, 0x00FF, 0, 0, "body", "Barrel",
     "A wooden barrel (d_a_tsubo type 3): Link lifts and throws it."},
    {"decoration", "stool", "Ostool", 0x747FFF3Fu, 0, 0x00FF, 0, 0, "body", "Stool",
     "A wooden stool (d_a_tsubo type 4): Link lifts and throws it."},
    {"decoration", "skull", "Odokuro", 0x757FFF3Fu, 0, 0x00FF, 0, 0, "body", "Skull",
     "A skull (d_a_tsubo type 5), as the skulls of Dragon Roost's and the Tower of the Gods' rooms: Link lifts and throws it."},
    {"decoration", "bucket", "Okioke", 0x767FFF3Fu, 0, 0x00FF, 0, 0, "body", "Bucket",
     "A wooden bucket (d_a_tsubo type 6): Link lifts and throws it."},
    {"decoration", "rock", "koisi1", 0x707FFFFFu, 0, 0x0000, 0, 0, "body", "Small rock",
     "A small rock Link lifts and throws (d_a_stone, as Dragon Roost's)."},
    // ---- ice and light
    {"decoration", "ice_block", "Ikori", 0x000000FFu, 0, 0x00FF, 0.5, 2.0, "solid", "Ice block (melts)",
     "A block of ice (d_a_obj_ice, no switch): fire melts it away. Its collision follows its size."},
    {"decoration", "lamp", "Lamp", 0x000000FFu, 0, 0x00FF, 0, 0, "body", "Oil lamp",
     "An oil lamp with a flame and its warm light (d_a_lamp, params 0xFF: it doesn't sway); a gust puts it out."},
    // ---- ambient: the weather tag (d_a_kytag00: a cylinder; no tint (byte 0 0xFF), the effect in byte 1; rot x: no switch)
    {"ambient", "snow", "ky_tag0", 0x01FA02FFu, 0x00FF, 0x0001, 0, 0, "none", "Snow",
     "Snowflakes falling inside a cylinder (the game's weather tag, effect 2: snow with a little fog), while Link is in it."},
    {"ambient", "dust", "ky_tag0", 0x01FA06FFu, 0x00FF, 0x0001, 0, 0, "none", "Dust motes",
     "Floating motes in the air (weather tag, effect 6: the Forbidden Woods' spores), while Link is in the tag's room."},
    // ---- ambient: models and lights
    {"ambient", "fireflies", "ho", 0x00000000u, 0, 0x00FF, 0, 0, "none", "Fireflies",
     "Fireflies drifting round the spot, each with a small cyan light (d_a_ff): \"count\" 1 to 16."},
};
// clang-format on

inline bool decor_kind(const std::string& a) { return a == "decoration" || a == "ambient"; }

inline const DecorVariant* decor_variant(const std::string& kind, const std::string& variant) {
    for (const auto& d : kDecorVariants)
        if (kind == d.kind && variant == d.variant) return &d;
    return nullptr;
}
inline std::string decor_variant_names(const std::string& kind) {
    std::string out;
    for (const auto& d : kDecorVariants)
        if (kind == d.kind) out += (out.empty() ? "" : ", ") + std::string(d.variant);
    return out;
}
// the weather tags (one per room: the game shows one weather at a time)
inline bool decor_weather(const std::string& variant) { return variant == "snow" || variant == "dust"; }
// the effects that need the template's particle bank, and the template that has them (the heat haze's particle is
// in Dragon Roost's stage bank: d_a_ykgr.h)
inline const char* decor_needs_template(const std::string& actor, const std::string&) {
    if (actor == "heat_shimmer") return "M_NewD2";
    return nullptr;
}

// The per-room limits: decorations and ambient effects come on top of the gameplay actors'
// points (room_actor_budget.h); the ambient effects
// keep to the port's particle budget (4 a step, guest_actor_services particle_budget), the heat haze counted.
inline constexpr unsigned kMaxRoomDecorations = 24, kMaxRoomAmbient = 4;
// A weather tag's cylinder: radius 1 to 120 m, height 2 to 120 m (defaults 10 m and 10 m)
inline constexpr double kWeatherRadiusMin = 1, kWeatherRadiusMax = 120, kWeatherHeightMin = 2, kWeatherHeightMax = 120;
inline constexpr unsigned kFirefliesMax = 16;

// ---- sized push blocks (the decoration variants with push: d_a_obj_movebox; docs/mod-stages.md "Push blocks of any size")
// The game's push blocks (types 0, 1, 5 and 12) are 150-unit cubes: their attributes (daObjMovebox::Attr_c, the RPX's
// M_attr) give the box's width (mScaleXZ) and height (mScaleY, mBoxHeight) to its ground and wall checks, and every type
// moves mGridSize = 75 units a push (half its width). The port sizes a block of a mod stage by its scale (the actor's
// scale: width on x and z, height on y): the model by the game's own base scale, the collision by the background
// matrix, and the box's checks and push step by the same factors (mod_stages.cpp, the movebox hooks).
inline constexpr double kPushBlockUnits = 150, kPushStepUnits = 75;
// metres: at least 0.6 m wide (a 30 cm step), at most 3 m (twice the game's); at least 0.35 m high: Link's grab needs a
// wall in front of him at his lowest wall check, 30.1 units above his feet (daPy_lk_c mAcchCir[0].SetWall(30.1, 35),
// setFrontWallType's lines from the top circle down), so a lower block is a step he can't take hold of
inline constexpr double kPushWidthMin = 0.6, kPushWidthMax = 3.0, kPushHeightMin = 0.35, kPushHeightMax = 3.0;
inline constexpr double kGrabWallUnits = 30.1;
// the width and height scale of a push block's fields (scale_y 0: as wide as high)
inline double push_height_scale(double scale, double scale_y) { return scale_y > 0 ? scale_y : scale; }
// a push block's width and height in game units, and the distance one push moves it
inline double push_width_units(double scale) { return kPushBlockUnits * scale; }
inline double push_height_units(double scale, double scale_y) { return kPushBlockUnits * push_height_scale(scale, scale_y); }
inline double push_step_units(double scale) { return kPushStepUnits * scale; }
// The attribute record of a sized block (Attr_c, 0x9C bytes, big-endian) from its type's: the box's width, height and
// immersion depth, the push step, the landing smoke and the rider's weight fall-off follow the size; the times, gravity
// and sounds stay. The culling box stays: the actor's culling matrix carries the size.
inline constexpr unsigned kMoveboxAttrBytes = 0x9C;
inline void push_scale_attributes(uint8_t* a, double width, double height) {
    auto get = [&](unsigned o) {
        const uint32_t u = uint32_t(a[o]) << 24 | uint32_t(a[o + 1]) << 16 | uint32_t(a[o + 2]) << 8 | a[o + 3];
        float f;
        std::memcpy(&f, &u, 4);
        return double(f);
    };
    auto put = [&](unsigned o, double v) {
        const float f = float(v);
        uint32_t u;
        std::memcpy(&u, &f, 4);
        a[o] = uint8_t(u >> 24), a[o + 1] = uint8_t(u >> 16), a[o + 2] = uint8_t(u >> 8), a[o + 3] = uint8_t(u);
    };
    put(0x0C, get(0x0C) * width);   // mGridSize: the push step
    put(0x10, get(0x10) * width);   // mShadowSize
    put(0x24, get(0x24) * width);   // mLandSmokeScale
    put(0x64, get(0x64) * height);  // mScaleY: the wall lines' height
    put(0x68, get(0x68) * height);  // mBoxHeight: afloat depth, the buoy's height
    put(0x6C, get(0x6C) / height);  // mImmersionRate (1 / its height)
    put(0x70, get(0x70) * width);   // mScaleXZ: the ground and wall check points
    put(0x74, get(0x74) / width);   // mInvRideRadius
}
// A scaled actor's scale that the port treats as a sized push block's (a sane range; 1 the game's own block)
inline bool push_sized(float x, float y, float z) {
    auto ok = [](float v) { return v >= 0.2f && v <= 2.5f; };
    return ok(x) && ok(y) && ok(z) && x == z && (std::fabs(x - 1.f) > 1e-4f || std::fabs(y - 1.f) > 1e-4f);
}

// The decoration's fields as the manifest gives them.
struct DecorFields {
    double scale = 1;                  // its size (the variant's range); a push block's width scale
    double scale_y = 0;                // a push block's height scale ("width_m" / "height_m"; 0: the same as scale)
    double radius = 10, height = 10;   // a weather tag's cylinder, metres
    unsigned count = 4;                // fireflies
    bool operator==(const DecorFields&) const = default;
};

// The table entry: tag (ACTR or SCOB), name, params, angle words, the three scale tenths.
struct DecorNative {
    std::string tag = "ACTR", name;
    uint32_t params = 0;
    uint16_t angle_x = 0, angle_z = 0x00FF;
    bool scaled = false;
    uint8_t scale[3] = {10, 10, 10};
};
inline bool decor_native(const std::string& kind, const std::string& variant, const DecorFields& f, DecorNative& n, std::string& why) {
    n = DecorNative{};
    const DecorVariant* d = decor_variant(kind, variant);
    if (!d) return why = kind + ": unknown variant \"" + variant + "\" (" + decor_variant_names(kind) + ")", false;
    n.name = d->name, n.params = d->params, n.angle_x = d->angle_x, n.angle_z = d->angle_z;
    if (kind == "ambient" && decor_weather(variant)) {
        // mode 1 (angle z): full strength within scale x * 500 units (the scale byte's tenths: 50 units each), fading out
        // over the edge ring beyond it (params byte 2, 10-unit steps: a fifth of the radius here); from the actor's height
        // up scale y * 5000 units (500 per tenth); the vertical fade (byte 3) 100 units below the bottom and above the top
        const double radius_units = f.radius * 100, height_units = f.height * 100;
        const uint32_t edge = uint32_t(std::clamp(std::lround(radius_units * 0.2 / 10), 1L, 250L));  // a fifth of the radius
        n.params = (n.params & 0xFF00FFFFu) | edge << 16;
        n.tag = "SCOB", n.scaled = true;
        n.scale[0] = n.scale[2] = uint8_t(std::clamp(std::lround(radius_units / 50), 1L, 255L));
        n.scale[1] = uint8_t(std::clamp(std::lround(std::ceil(height_units / 500)), 1L, 255L));
        return true;
    }
    if (kind == "ambient" && variant == "fireflies") {
        // d_a_ff: bits 0-7 the extra fireflies it spawns within 5 m (the first is the actor itself)
        n.params = uint32_t(std::clamp(f.count, 1u, kFirefliesMax) - 1);
        return true;
    }
    if (d->push) {  // a push block's size in tenths: its width scale on x and z, its height scale on y (the port takes the exact size)
        const double sy = f.scale_y > 0 ? f.scale_y : f.scale;
        if (std::fabs(f.scale - 1) > 1e-6 || std::fabs(sy - 1) > 1e-6) {
            n.tag = "SCOB", n.scaled = true;
            n.scale[0] = n.scale[2] = uint8_t(std::clamp(std::lround(f.scale * 10), 1L, 255L));
            n.scale[1] = uint8_t(std::clamp(std::lround(sy * 10), 1L, 255L));
        }
        return true;
    }
    if (d->scale_max > 0 && std::fabs(f.scale - 1) > 1e-6) {  // (the manifest gives a variant's own default size when "scale" is left out)
        const auto s10 = uint8_t(std::clamp(std::lround(f.scale * 10), 1L, 255L));
        n.tag = "SCOB", n.scaled = true;
        n.scale[0] = n.scale[1] = n.scale[2] = s10;
    }
    return true;
}

}  // namespace mod_stages
