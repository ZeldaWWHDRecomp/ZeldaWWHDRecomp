// SPDX-License-Identifier: MPL-2.0
// Mod stages: camera zones (docs/mod-stages.md, "Camera zones"). A room's "cameras" entry is a box of its floor where
// the game's camera takes a set-up of its own in place of the free follow camera: a fixed shot, an eye that turns to
// follow Link, the tower camera round a middle, or one of the game's closer follow cameras, the way Nintendo's
// dungeons handle tight places.
//
// It is the game's own camera data (decomp wwhd_src d/d_camera_bg.cpp, d_camera_mode.cpp, d_bg_s.cpp): a room's
// camera list (room.dzr RCAM: a camera type by name, the index of its arrow, a field of view and a blend time) and its
// arrows (RARO: a position and angles), and floor triangles whose info word 2 names an entry of that list (bits 8-15,
// dBgS::GetRoomCamId). Each frame the camera reads the ground under Link's head (mRoomMapToolCameraIdx); while it is
// such a triangle, dCamera_c::GetCameraTypeFromMapToolID takes that entry's type and arrow, and off it the camera
// goes back to the stage's own type. The stage builder writes them (stage_builder.py camera_chunks, camera_ids).
//
// Stick input is the game's: Link walks relative to the camera (dCamera_c::mAngleY, the inverse of the camera's yaw),
// and when a fixed camera starts or its eye moves while the stick is held, the game keeps his heading until the stick
// is let go or turned (the DMC system, d_camera_run.cpp; dCamera_c::setDMCAngle, d_camera_mode.cpp onStyleChange): a
// steady stick goes on in a straight line across a cut. That is right for a straight stair or corridor; on a spiral
// it walks Link into the wall. "stick_follows_camera" lets the port drop that hold each frame while the camera is the
// zone's (mod_stages.cpp camera_zone_tick), so the stick is always relative to the camera Link sees: with eyes behind
// him along a spiral, a steady stick takes him round and down it.
// Pure code, unit-tested in runtime/tools/mod_stages_test.cpp.
#pragma once
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "mod_json.h"

namespace mod_stages {

inline constexpr unsigned kMaxCameraZones = 8;   // per room (stage_builder.py MAX_CAMERA_ZONES)
inline constexpr unsigned kMaxCameraEyes = 32;   // a look_at_link zone's path of eyes (all of the room's list)
inline constexpr unsigned kMaxCameraShots = 32;  // the room's camera list: every zone's shots (MAX_CAMERA_SHOTS)

// The game camera types a style becomes (dCamera_c::types[] by name; stage_builder.py CAMERA_TYPES)
struct CameraVariant {
    const char* name;  // the manifest's
    const char* type;  // the game's camera type
};
// "follow": the game's follow cameras that sit closer or higher than the stage's own (their distances: d_cam_param
// styles; corridor 1.8 to 2.2 m behind Link, small_room 1 to 3.5 m)
inline constexpr CameraVariant kFollowVariants[] = {
    {"corridor", "Corridor"}, {"passage", "DungeonPassage"}, {"small_room", "SmallRoom"}, {"room", "Room"},  {"dungeon", "Dungeon"},
    {"wide", "DungeonWide"},  {"down", "DungeonDown"},       {"up", "DungeonUp"},          {"stairs", "DStairs"}, {"overlook", "OverLook"}};
// "tower": the game's tower cameras round a vertical axis (the middle): "outside" the tower outside Dragon Roost's
// and the Tower of the Gods' kind (Tower), "above" higher and from farther (TowerUp), "inside" from the far side of a
// round room's middle, as in the Forsaken Fortress tower (MajTower)
inline constexpr CameraVariant kTowerVariants[] = {{"outside", "Tower"}, {"above", "TowerUp"}, {"inside", "MajTower"}};

struct CameraZone {
    std::string id;
    std::array<double, 3> min{}, max{};  // the box: floor triangles whose middle is inside switch the camera
    std::string style;                   // fixed, look_at_link, tower, follow
    std::string variant;                 // follow and tower: kFollowVariants / kTowerVariants
    std::array<double, 3> eye{}, target{}, axis{};
    struct Eye {
        std::array<double, 3> at{}, eye{};  // where Link stands, the eye for that stretch
        bool operator==(const Eye&) const = default;
    };
    std::vector<Eye> path;  // look_at_link: several eyes, each for the floor nearest its "at"
    bool smooth = false;    // look_at_link: the eye follows Link more softly (SmoothFixdPosC)
    unsigned fov = 0;       // fixed and look_at_link: degrees (0: the type's own)
    unsigned blend = 0;     // fixed and look_at_link: frames (30 a second) the camera takes to get there (0: the type's own)
    bool stick_follows_camera = false;  // fixed and look_at_link: no heading hold across cuts (see above)
    bool operator==(const CameraZone&) const = default;
};

namespace camera_detail {
using mods::json::Value;
inline bool vec(const Value& v, std::array<double, 3>& p, double limit = 100000) {
    if (v.type != Value::Object) return false;
    for (const auto& [k, x] : v.object)
        if (k != "x" && k != "y" && k != "z") return false;
    const char* names[3] = {"x", "y", "z"};
    for (int i = 0; i < 3; ++i) {
        const Value& c = v.get(names[i]);
        if (c.type != Value::Number || !std::isfinite(c.number) || std::fabs(c.number) > limit) return false;
        p[i] = c.number;
    }
    return true;
}
inline bool small(const Value& v, unsigned lo, unsigned hi, unsigned& out) {
    if (v.type != Value::Number || !std::isfinite(v.number) || std::floor(v.number) != v.number || v.number < lo || v.number > hi) return false;
    out = unsigned(v.number);
    return true;
}
template <size_t N>
inline const char* find_variant(const CameraVariant (&list)[N], const std::string& name) {
    for (const auto& v : list)
        if (name == v.name) return v.type;
    return nullptr;
}
template <size_t N>
inline std::string variant_names(const CameraVariant (&list)[N]) {
    std::string s;
    for (const auto& v : list) s += (s.empty() ? "" : ", ") + std::string(v.name);
    return s;
}
inline bool valid_id(const std::string& s) {
    if (s.empty() || s.size() > 32) return false;
    for (char c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')) return false;
    return true;
}
}  // namespace camera_detail

// One entry of a room's "cameras". False with a reason.
inline bool parse_camera_zone(const mods::json::Value& v, CameraZone& z, std::string& why) {
    using namespace camera_detail;
    z = CameraZone{};
    static const char* const kKeys[] = {"id", "box", "style", "variant", "eye", "target", "axis", "path", "smooth", "fov", "blend_frames",
                                        "stick_follows_camera"};
    if (v.type != Value::Object) return why = "a camera zone is {\"id\", \"box\", \"style\", ...}", false;
    for (const auto& [k, x] : v.object) {
        bool known = false;
        for (const char* n : kKeys) known |= k == n;
        if (!known) return why = "a camera zone has id, box, style, variant, eye, target, axis, path, smooth, fov, blend_frames and stick_follows_camera (not \"" + k + "\")", false;
    }
    if (v.get("id").type != Value::String || !valid_id(v.get("id").text)) return why = "a camera zone needs an \"id\" (lowercase letters, digits, - _ . (1 to 32))", false;
    z.id = v.get("id").text;
    const std::string at = "camera zone " + z.id + ": ";
    const Value& box = v.get("box");
    bool box_ok = box.type == Value::Object && box.object.size() == 2 && vec(box.get("min"), z.min) && vec(box.get("max"), z.max);
    for (int i = 0; box_ok && i < 3; ++i) box_ok = z.min[i] < z.max[i];
    if (!box_ok) return why = at + "\"box\" is {\"min\", \"max\"} with min below max", false;
    z.style = v.get("style").string();
    const bool fixed = z.style == "fixed", look = z.style == "look_at_link", tower = z.style == "tower", follow = z.style == "follow";
    if (!fixed && !look && !tower && !follow) return why = at + "\"style\" is fixed, look_at_link, tower or follow", false;
    auto given = [&](const char* k) { return v.get(k).type != Value::Null; };
    auto only = [&](std::initializer_list<const char*> allowed) -> std::string {
        for (const char* k : {"variant", "eye", "target", "axis", "path", "smooth", "fov", "blend_frames", "stick_follows_camera"}) {
            bool ok = false;
            for (const char* a : allowed) ok |= std::string(k) == a;
            if (!ok && given(k)) return k;
        }
        return "";
    };
    std::string extra;
    if (fixed) {
        extra = only({"eye", "target", "fov", "blend_frames", "stick_follows_camera"});
        if (!vec(v.get("eye"), z.eye) || !vec(v.get("target"), z.target))
            return why = at + "a fixed camera needs \"eye\" (where it stands) and \"target\" (the point it looks at)", false;
        const double dx = z.target[0] - z.eye[0], dy = z.target[1] - z.eye[1], dz = z.target[2] - z.eye[2];
        if (dx * dx + dy * dy + dz * dz < 1) return why = at + "the target must be away from the eye", false;
        if (std::sqrt(dx * dx + dz * dz) < 1e-3 * std::fabs(dy)) return why = at + "a fixed camera can't look straight up or down: move the target aside", false;
    } else if (look) {
        extra = only({"eye", "path", "smooth", "fov", "blend_frames", "stick_follows_camera"});
        const Value& path = v.get("path");
        if (given("eye") == (path.type != Value::Null))
            return why = at + "a look_at_link camera has an \"eye\", or a \"path\" of eyes [{\"at\", \"eye\"}, ...]", false;
        if (given("eye") && !vec(v.get("eye"), z.eye)) return why = at + "invalid \"eye\"", false;
        if (path.type != Value::Null) {
            if (path.type != Value::Array || path.array.size() < 2 || path.array.size() > kMaxCameraEyes)
                return why = at + "\"path\" is 2 to " + std::to_string(kMaxCameraEyes) + " eyes [{\"at\", \"eye\"}, ...]", false;
            for (const auto& e : path.array) {
                CameraZone::Eye x;
                if (e.type != Value::Object || e.object.size() != 2 || !vec(e.get("at"), x.at) || !vec(e.get("eye"), x.eye))
                    return why = at + "each eye of the path is {\"at\": where Link stands, \"eye\": the camera's place}", false;
                z.path.push_back(x);
            }
        }
        if (given("smooth")) {
            if (v.get("smooth").type != Value::Bool) return why = at + "\"smooth\" is true or false", false;
            z.smooth = v.get("smooth").boolean;
        }
    } else if (tower) {
        extra = only({"axis", "variant"});
        if (!vec(v.get("axis"), z.axis)) return why = at + "a tower camera needs \"axis\": a point on the vertical line it turns round", false;
        z.variant = given("variant") ? v.get("variant").string() : "inside";
        if (!find_variant(kTowerVariants, z.variant)) return why = at + "a tower camera's \"variant\" is " + variant_names(kTowerVariants), false;
    } else {
        extra = only({"variant"});
        z.variant = v.get("variant").string();
        if (!find_variant(kFollowVariants, z.variant)) return why = at + "a follow camera's \"variant\" is " + variant_names(kFollowVariants), false;
    }
    if (!extra.empty())
        return why = at + "\"" + extra + "\" is not a field of a " + z.style + " camera" +
                     (extra == "fov" || extra == "blend_frames" || extra == "stick_follows_camera" ? " (fov, blend_frames and stick_follows_camera are for fixed and look_at_link)" : ""), false;
    if (given("fov") && !small(v.get("fov"), 20, 120, z.fov)) return why = at + "\"fov\" is 20 to 120 (degrees)", false;
    if (given("blend_frames") && !small(v.get("blend_frames"), 1, 254, z.blend)) return why = at + "\"blend_frames\" is 1 to 254 (frames, 30 a second)", false;
    if (given("stick_follows_camera")) {
        if (v.get("stick_follows_camera").type != Value::Bool) return why = at + "\"stick_follows_camera\" is true or false", false;
        z.stick_follows_camera = v.get("stick_follows_camera").boolean;
    }
    return true;
}

// the zone's entries of the room's camera list (one, or one per eye of a path)
inline unsigned camera_shot_count(const CameraZone& z) { return z.path.empty() ? 1 : unsigned(z.path.size()); }

// The zone whose entry of the room's camera list is `entry` (the camera's mRoomMapToolCameraIdx), or nullptr.
inline const CameraZone* camera_zone_of_entry(const std::vector<CameraZone>& zones, int entry) {
    if (entry < 0) return nullptr;
    unsigned first = 0;
    for (const auto& z : zones) {
        const unsigned n = camera_shot_count(z);
        if (unsigned(entry) < first + n) return &z;
        first += n;
    }
    return nullptr;
}

// The angles of a fixed shot's arrow (degrees): x down from level, y about the vertical axis (0 towards +z, 90 towards
// +x), as the game's FixdFrm reads them (d_camera_engine.cpp fixedFrameCamera: cSGlobe(3000, -angle.x, angle.y) from
// the eye).
inline std::array<double, 2> camera_angles(const std::array<double, 3>& eye, const std::array<double, 3>& target) {
    const double dx = target[0] - eye[0], dy = target[1] - eye[1], dz = target[2] - eye[2];
    const double kDeg = 180.0 / 3.14159265358979323846;
    return {std::atan2(-dy, std::sqrt(dx * dx + dz * dz)) * kDeg, std::atan2(dx, dz) * kDeg};
}

// The zone as the stage builder's recipe has it: {"min", "max", "shots": [{"type", "eye"?, "angle"?, "fov"?, "frames"?,
// "at"?}]} (stage_builder.py check_cameras).
inline mods::json::Value camera_recipe(const CameraZone& z) {
    using mods::json::Value;
    using namespace camera_detail;
    auto vec_value = [](const std::array<double, 3>& p) {
        Value v;
        v.type = Value::Array;
        for (double c : p) v.array.push_back(Value(c));
        return v;
    };
    Value out;
    out["min"] = vec_value(z.min);
    out["max"] = vec_value(z.max);
    Value& shots = out["shots"];
    shots.type = Value::Array;
    auto shot = [&](const char* type) {
        Value s;
        s["type"] = type;
        if (z.fov) s["fov"] = Value(double(z.fov));
        if (z.blend) s["frames"] = Value(double(z.blend));
        return s;
    };
    if (z.style == "fixed") {
        Value s = shot("FixdFrm");
        s["eye"] = vec_value(z.eye);
        const auto a = camera_angles(z.eye, z.target);
        Value& ang = s["angle"];
        ang.type = Value::Array;
        ang.array = {Value(a[0]), Value(a[1])};
        shots.array.push_back(s);
    } else if (z.style == "look_at_link") {
        const char* type = z.smooth ? "SmoothFixdPosC" : "FixdPos";
        if (z.path.empty()) {
            Value s = shot(type);
            s["eye"] = vec_value(z.eye);
            shots.array.push_back(s);
        }
        for (const auto& e : z.path) {
            Value s = shot(type);
            s["eye"] = vec_value(e.eye);
            s["at"] = vec_value(e.at);
            shots.array.push_back(s);
        }
    } else if (z.style == "tower") {
        Value s = shot(find_variant(kTowerVariants, z.variant));
        s["eye"] = vec_value(z.axis);
        shots.array.push_back(s);
    } else {
        shots.array.push_back(shot(find_variant(kFollowVariants, z.variant)));
    }
    return out;
}

}  // namespace mod_stages
