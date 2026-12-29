// SPDX-License-Identifier: MPL-2.0
// World editor: the open mod's stages (docs/mod-stages.md): list them, add a stage or a room from a ground model
// in the package, set any of a stage's fields, check them (structured problems: the manifest's rules, rooms that
// can't be reached with the keys the stage gives, ground models without UVs or named materials), and rebuild
// them from the package's files (the stage Link is in loads again where he stands). Each change is one undo step;
// a change takes effect in the game with the next rebuild.
#include <array>
#include <functional>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "../mods/guest_png.h"
#include "../mods/mod_stages_check.h"
#include "commands.h"

namespace editor {
namespace {
namespace fs = std::filesystem;
std::string text(const Value& p, const char* key) { return p.get(key).string(); }
Value* stage_by_id(Value& m, const std::string& id) {
    for (auto& v : m["stages"].array)
        if (v.get("id").string() == id) return &v;
    return nullptr;
}
Value point_value(double x, double y, double z) {
    Value v;
    v["x"] = std::round(x * 10) / 10;
    v["y"] = std::round(y * 10) / 10;
    v["z"] = std::round(z * 10) / 10;
    return v;
}
std::vector<uint8_t> read_bytes(const fs::path& p, size_t limit) {
    std::error_code ec;
    if (!fs::is_regular_file(p, ec) || fs::is_symlink(p, ec) || fs::file_size(p, ec) > limit) return {};
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {});
}
// A ground model's bounds (game units: the model's metres x 100), with its nodes' transforms (translation, rotation,
// scale or matrix, parents first) and from the positions themselves when an accessor has no min / max (editor gap 3).
bool glb_bounds(const std::vector<uint8_t>& b, double lo[3], double hi[3]) {
    auto le32 = [&](size_t o) { return uint32_t(b[o]) | uint32_t(b[o + 1]) << 8 | uint32_t(b[o + 2]) << 16 | uint32_t(b[o + 3]) << 24; };
    if (b.size() < 20 || std::memcmp(b.data(), "glTF", 4) != 0) return false;
    const uint32_t length = le32(12);
    if (20 + uint64_t(length) > b.size()) return false;
    Value doc;
    try {
        doc = mods::json::parse(std::string(reinterpret_cast<const char*>(b.data() + 20), length));
    } catch (...) {
        return false;
    }
    size_t bin = 0, bin_size = 0;  // the BIN chunk
    if (20 + uint64_t(length) + 8 <= b.size() && le32(24 + length) == 0x004E4942) {
        bin = 28 + length;
        bin_size = std::min<size_t>(le32(20 + length), b.size() - bin);
    }
    using M = std::array<double, 16>;  // column-major, as glTF
    const M identity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    auto mul = [](const M& x, const M& y) {
        M r{};
        for (int c = 0; c < 4; ++c)
            for (int rr = 0; rr < 4; ++rr)
                for (int k = 0; k < 4; ++k) r[c * 4 + rr] += x[k * 4 + rr] * y[c * 4 + k];
        return r;
    };
    auto local = [&](const Value& n) {
        if (n.get("matrix").array.size() == 16) {
            M m;
            for (int i = 0; i < 16; ++i) m[i] = n.get("matrix").array[i].number;
            return m;
        }
        double t[3] = {0, 0, 0}, q[4] = {0, 0, 0, 1}, sc[3] = {1, 1, 1};
        if (n.get("translation").array.size() == 3) for (int i = 0; i < 3; ++i) t[i] = n.get("translation").array[i].number;
        if (n.get("rotation").array.size() == 4) for (int i = 0; i < 4; ++i) q[i] = n.get("rotation").array[i].number;
        if (n.get("scale").array.size() == 3) for (int i = 0; i < 3; ++i) sc[i] = n.get("scale").array[i].number;
        const double x = q[0], y = q[1], z = q[2], w = q[3];
        const double r[9] = {1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w),
                             2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w),
                             2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)};
        M m = {r[0] * sc[0], r[1] * sc[0], r[2] * sc[0], 0, r[3] * sc[1], r[4] * sc[1], r[5] * sc[1], 0,
               r[6] * sc[2], r[7] * sc[2], r[8] * sc[2], 0, t[0], t[1], t[2], 1};
        return m;
    };
    const auto& nodes = doc.get("nodes").array;
    std::vector<int> parent(nodes.size(), -1);
    for (size_t i = 0; i < nodes.size(); ++i)
        for (const auto& c : nodes[i].get("children").array)
            if (c.type == Value::Number && size_t(c.number) < nodes.size()) parent[size_t(c.number)] = int(i);
    std::function<M(size_t, int)> world = [&](size_t i, int depth) -> M {
        if (depth > 64) return identity;
        const M l = local(nodes[i]);
        return parent[i] < 0 ? l : mul(world(size_t(parent[i]), depth + 1), l);
    };
    bool any = false;
    for (int k = 0; k < 3; ++k) lo[k] = 1e30, hi[k] = -1e30;
    auto add = [&](const M& m, double x, double y, double z) {
        const double v[3] = {m[0] * x + m[4] * y + m[8] * z + m[12], m[1] * x + m[5] * y + m[9] * z + m[13], m[2] * x + m[6] * y + m[10] * z + m[14]};
        for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], v[k] * 100), hi[k] = std::max(hi[k], v[k] * 100);
        any = true;
    };
    const auto& accessors = doc.get("accessors").array;
    const auto& views = doc.get("bufferViews").array;
    auto positions = [&](const M& m, const Value& acc) {
        if (acc.get("min").array.size() == 3 && acc.get("max").array.size() == 3) {
            double mn[3], mx[3];
            for (int k = 0; k < 3; ++k) mn[k] = acc.get("min").array[k].number, mx[k] = acc.get("max").array[k].number;
            for (int c = 0; c < 8; ++c) add(m, c & 1 ? mx[0] : mn[0], c & 2 ? mx[1] : mn[1], c & 4 ? mx[2] : mn[2]);
            return;
        }
        // no min / max: the positions themselves (float VEC3 in the BIN chunk)
        if (!bin || acc.get("componentType").number != 5126 || acc.get("type").string() != "VEC3") return;
        const Value& bv = acc.get("bufferView");
        if (bv.type != Value::Number || size_t(bv.number) >= views.size()) return;
        const Value& view = views[size_t(bv.number)];
        const size_t stride = view.get("byteStride").type == Value::Number ? size_t(view.get("byteStride").number) : 12;
        const size_t start = size_t(view.get("byteOffset").number) + size_t(acc.get("byteOffset").number);
        const size_t count = size_t(acc.get("count").number);
        if (stride < 12 || count == 0 || start + (count - 1) * stride + 12 > bin_size) return;
        for (size_t i = 0; i < count; ++i) {
            float f[3];
            std::memcpy(f, b.data() + bin + start + i * stride, 12);
            add(m, f[0], f[1], f[2]);
        }
    };
    const auto& meshes = doc.get("meshes").array;
    for (size_t i = 0; i < nodes.size(); ++i) {
        const Value& mi = nodes[i].get("mesh");
        if (mi.type != Value::Number || size_t(mi.number) >= meshes.size()) continue;
        const M m = world(i, 0);
        for (const auto& pr : meshes[size_t(mi.number)].get("primitives").array) {
            const Value& at = pr.get("attributes").get("POSITION");
            if (at.type == Value::Number && size_t(at.number) < accessors.size()) positions(m, accessors[size_t(at.number)]);
        }
    }
    return any;
}
// a ground path in the package: relative, "/"-separated, a .glb
bool ground_path(const std::string& g) { return mod_stages::package_glb(g); }
}  // namespace

Value Session::stage_problems(const Package& pkg, const std::string& only) const {
    const auto problems = mod_stages::check(pkg.manifest, [&](const std::string& path) { return read_bytes(fs::path(pkg.dir) / path, 32u << 20); }, only,
                                            [](const std::vector<uint8_t>& png) {
                                                try {
                                                    return picture_packer::has_alpha(guestmods::hud::decode_room_png(png).rgba);
                                                } catch (const std::exception&) {
                                                    return true;  // unreadable: the build says so
                                                }
                                            });
    Value list;
    list.type = Value::Array;
    for (const auto& pr : problems) {
        Value v;
        v["severity"] = pr.severity;
        if (!pr.stage.empty()) v["stage"] = pr.stage;
        if (!pr.field.empty()) v["field"] = pr.field;
        v["message"] = pr.message;
        list.array.push_back(v);
    }
    return list;
}

Value Session::dispatch_stages(const std::string& command, const Value& p, std::string& why, bool& ok, bool& handled) {
    Value r;
    ok = false;
    handled = true;
    // a change of stage "stage": one undo step
    auto stage_edit = [&](const std::string& label, const std::function<bool(Value&, Value&, std::string&)>& set) {
        Package* pkg = package(p, why);
        if (!pkg) return;
        const std::string id = text(p, "stage");
        ok = change(*pkg, label, [&](Value& m, std::string& w) {
            Value* s = stage_by_id(m, id);
            if (!s) return w = "no stage \"" + id + "\" in " + pkg->mod + " (list_stages)", false;
            return set(m, *s, w);
        }, r, why);
        if (ok) {
            r["stage"] = id;
            r["next"] = "rebuild_stage to see the change in the game";
        }
    };
    // a room's spawn: the given one, else the middle of the ground model's bounds, on its lowest point
    auto spawn_for = [&](Package& pkg, const std::string& ground, Value& spawn, unsigned point) {
        if (p.get("spawn").type == Value::Object) {
            spawn["position"] = p.get("spawn");
        } else {
            double lo[3], hi[3];
            const auto bytes = read_bytes(fs::path(pkg.dir) / ground, 16u << 20);
            if (!bytes.empty() && glb_bounds(bytes, lo, hi)) {
                spawn["position"] = point_value((lo[0] + hi[0]) / 2, lo[1], (lo[2] + hi[2]) / 2);
                r["spawn_note"] = "the spawn is the middle of the model's bounds, on its lowest point: check it (or give \"spawn\")";
            } else {
                spawn["position"] = point_value(0, 0, 0);
                r["spawn_note"] = "the ground model's bounds are unknown: the spawn is at the origin (give \"spawn\")";
            }
        }
        spawn["point"] = double(point);
        spawn["angle"] = p.get("angle").type == Value::Number ? p.get("angle").number : 0.0;
    };

    if (command == "place_in_stage") {
        // what goes where Link (or the camera, or a position) is: in a room of the stage, or (an entry) in a game room
        Package* pkg = package(p, why);
        if (!pkg) return r;
        Place place;
        if (!where(p, place, why)) return r;
        const std::string what = text(p, "what"), id = text(p, "stage");
        std::string here_stage;  // the package's stage id Link is in ("" a game stage)
        if (host_)
            for (const auto& b : host_->mod_stages())
                if (b.name == place.stage && b.mod == pkg->mod) here_stage = b.id;
        // at = position: "stage" names the package's stage (its id), "room" one of its rooms
        if (p.get("at").string() == "position" && place.stage == id) here_stage = id;
        if (what != "entry" && here_stage != id)
            return why = "go into stage " + id + " first (warp with \"stage\": \"stage:" + pkg->mod + "/" + id + "\"), or give at = position with \"room\"", r;
        if (what == "entry" && !here_stage.empty()) return why = "an entry is in a room of the game (the way in): stand there first", r;
        // editor MCP gap 5: at = position puts a thing exactly there (no "1.5 m / 3 m ahead"); "angle" (degrees) is the
        // way it faces (a door, a spawn, a chest's front, an enemy...), else as before from Link's or the camera's facing
        const bool exact = p.get("at").string() == "position";
        const bool given_angle = p.get("angle").type == Value::Number;
        const double yaw = given_angle ? p.get("angle").number : place.angle * 360.0 / 65536.0;
        auto face = [&](double turn) { return given_angle ? std::round(std::fmod(std::fmod(p.get("angle").number, 360) + 360, 360)) : std::round(std::fmod(yaw + turn, 360)); };
        auto box = [&](double sx, double sy, double sz) {
            Value b;
            const double w = p.get("size").get("x").type == Value::Number ? p.get("size").get("x").number : sx;
            const double h = p.get("size").get("y").type == Value::Number ? p.get("size").get("y").number : sy;
            const double d = p.get("size").get("z").type == Value::Number ? p.get("size").get("z").number : sz;
            b["min"] = point_value(place.position.x - w / 2, place.position.y - 50, place.position.z - d / 2);
            b["max"] = point_value(place.position.x + w / 2, place.position.y - 50 + h, place.position.z + d / 2);
            return b;
        };
        const std::string room = std::to_string(place.room);
        stage_edit("Place " + what, [&](Value&, Value& s, std::string& w) {
            auto list = [&](Value& parent, const char* key) -> Value& {
                Value& l = parent[key];
                if (l.type != Value::Array) l.type = Value::Array;
                return l;
            };
            Value* rv = nullptr;
            for (auto& v : s["rooms"].array)
                if (v.get("room").number == place.room) rv = &v;
            if (what != "entry" && !rv) return w = "the stage has no room " + room, false;
            const std::string item_id = p.get("id").type == Value::String ? p.get("id").text : what + "-" + std::to_string(int(std::fabs(place.position.x)) % 10000);
            if (what == "spawn") {
                // how Link arrives: stand (default), fall (from above) or door: he comes through a door of this room into
                // it (the nearest, or "door" its index), as in the game's dungeons. The game starts him in the room on the
                // door's other side, in its doorway: the spawn is that room's (an exit or warp to it names that room).
                const std::string start = p.get("start").string();
                if (!start.empty() && start != "stand" && start != "fall" && start != "door") return w = "start is stand, fall or door", false;
                int door = -1;
                Value* home = rv;  // the room whose spawns list holds it
                unsigned from = place.room;
                if (start == "door") {
                    const auto& ds = s.get("doors").array;
                    auto joins = [&](size_t i) {  // a door between this room and another
                        const auto& rr = ds[i].get("rooms").array;
                        return rr.size() == 2 && rr[0].number != rr[1].number && (rr[0].number == place.room || rr[1].number == place.room);
                    };
                    if (p.get("door").type == Value::Number) {
                        door = int(p.get("door").number);
                        if (door < 0 || size_t(door) >= ds.size() || !joins(size_t(door))) return w = "door " + std::to_string(door) + " is not a door between room " + room + " and another room", false;
                    } else {
                        double best = 0;
                        for (size_t i = 0; i < ds.size(); i++) {
                            if (!joins(i)) continue;
                            const double dx = ds[i].get("position").get("x").number - place.position.x, dz = ds[i].get("position").get("z").number - place.position.z;
                            if (door < 0 || dx * dx + dz * dz < best) door = int(i), best = dx * dx + dz * dz;
                        }
                        if (door < 0) return w = "room " + room + " has no door to another room for Link to come in through (place one first)", false;
                    }
                    const auto& rr = ds[size_t(door)].get("rooms").array;
                    from = unsigned(rr[0].number == place.room ? rr[1].number : rr[0].number);
                    home = nullptr;
                    for (auto& v : s["rooms"].array)
                        if (v.get("room").number == from) home = &v;
                    if (!home) return w = "the stage has no room " + std::to_string(from), false;
                } else if (p.get("door").type != Value::Null)
                    return w = "\"door\" is for a door spawn (start door)", false;
                auto arrival = [&](Value& q) {
                    if (start.empty()) return;
                    if (start == "stand") q.object.erase("start");
                    else q["start"] = start;
                    if (door >= 0) q["door"] = double(door);
                    else q.object.erase("door");
                };
                Value sp;
                unsigned point = 0;
                for (const auto& v : s["rooms"].array)
                    for (const auto& q : v.get("spawns").array) point = std::max(point, unsigned(q.get("point").number) + 1);
                if (p.get("point").type == Value::Number) {
                    for (auto& v : s["rooms"].array) {
                        auto& qs = list(v, "spawns").array;
                        for (size_t k = 0; k < qs.size(); k++)
                            if (qs[k].get("point").number == p.get("point").number) {
                                Value q = qs[k];
                                q["position"] = point_value(place.position.x, place.position.y, place.position.z), q["angle"] = std::round(yaw);
                                arrival(q);
                                if (&v != home && (start == "door" || &v != rv)) {  // a door spawn is its from-room's
                                    if (qs.size() == 1) return w = "room " + std::to_string(int(v.get("room").number)) + " keeps at least one spawn", false;
                                    qs.erase(qs.begin() + long(k));
                                    list(*home, "spawns").array.push_back(q);
                                } else
                                    qs[k] = q;
                                r["moved"] = q;
                                if (door >= 0) r["note"] = "Link comes through door " + std::to_string(door) + " from room " + std::to_string(from) + " into room " + room + ": the spawn is room " + std::to_string(from) + "'s (an exit or warp to it names room " + std::to_string(from) + ", point " + std::to_string(int(q.get("point").number)) + ")";
                                return true;
                            }
                    }
                    point = unsigned(p.get("point").number);
                }
                sp["point"] = double(point);
                sp["position"] = point_value(place.position.x, place.position.y, place.position.z);
                sp["angle"] = std::round(yaw);
                arrival(sp);
                list(*home, "spawns").array.push_back(sp);
                r["added"] = sp;
                if (door >= 0) r["note"] = "Link comes through door " + std::to_string(door) + " from room " + std::to_string(from) + " into room " + room + ": he appears in its doorway, the door opens and he dashes in; the spawn is room " + std::to_string(from) + "'s (an exit or warp to it names room " + std::to_string(from) + ", point " + std::to_string(point) + ")";
            } else if (what == "exit") {
                if (p.get("to").type != Value::Object) return w = "an exit needs \"to\": a place of the game {stage, room, point}, or {room, point} of this stage", false;
                Value e;
                e["id"] = item_id;
                e["box"] = box(400, 200, 400);
                e["to"] = p.get("to");
                list(*rv, "exits").array.push_back(e);
                r["added"] = e;
                r["note"] = "the floor inside the box takes Link out: keep it on floor (rebuild_stage reports a box on no floor)";
            } else if (what == "door") {
                if (p.get("to_room").type != Value::Number) return w = "a door needs \"to_room\": the room on its other side", false;
                Value d;
                d["position"] = point_value(place.position.x, place.position.y, place.position.z);
                d["angle"] = std::round(yaw);
                d["rooms"].type = Value::Array;
                d["rooms"].array = {Value(double(place.room)), p.get("to_room")};
                if (p.get("lock").type == Value::String) d["lock"] = p.get("lock").text;
                if (p.get("switch").type == Value::Number || p.get("switch").type == Value::String) d["switch"] = p.get("switch");
                if (p.get("back_switch").type == Value::Number || p.get("back_switch").type == Value::String) d["back_switch"] = p.get("back_switch");
                if (p.get("to_room").number == place.room) {  // a door of this room only (a sealed one, the keep's door with its grille)
                    d["rooms"].array = {Value(double(place.room))};
                }
                list(s, "doors").array.push_back(d);
                r["added"] = d;
                if (exact && !given_angle) r["angle_note"] = "no \"angle\" given: it faces the way Link (or the camera) faces; give \"angle\" (degrees) for the door's own";
                r["note"] = "the door stands where Link stands, facing the way he faces: leave a 3 m wide, 3 m high opening in both rooms there";
            } else if (what == "warp") {
                Value wv;
                wv["id"] = item_id;
                wv["room"] = double(place.room);
                wv["position"] = point_value(place.position.x, place.position.y, place.position.z);
                wv["size"] = point_value(200, 200, 200);
                if (p.get("to").type == Value::Object) wv["to"] = p.get("to");
                if (p.get("after").type == Value::String) wv["after"] = p.get("after").text;  // a chest of the stage that opens it
                list(s, "warps").array.push_back(wv);
                r["added"] = wv;
            } else if (what == "checkpoint") {
                // where Link comes back after a fall once he has stood here (the game's restart, as its doors set it): a box
                // at his feet (size, default 4 m square, 3 m high), facing his way
                Value cv;
                cv["id"] = item_id;
                cv["room"] = double(place.room);
                cv["position"] = point_value(place.position.x, place.position.y, place.position.z);
                cv["size"] = p.get("size").type == Value::Object ? p.get("size") : point_value(400, 300, 400);
                cv["angle"] = std::round(yaw);
                list(s, "checkpoints").array.push_back(cv);
                r["added"] = cv;
                r["note"] = "once Link has stood in this box, a fall brings him back here, facing this way (until he stands in another, or goes through a door)";
            } else if (what == "entry") {
                Value e;
                e["id"] = item_id;
                e["stage"] = place.stage;
                e["room"] = double(place.room);
                e["position"] = point_value(place.position.x, place.position.y, place.position.z);
                e["size"] = point_value(200, 200, 200);
                e["to"]["room"] = p.get("to_room").type == Value::Number ? p.get("to_room").number : 0.0;
                e["to"]["point"] = p.get("to_point").type == Value::Number ? p.get("to_point").number : 0.0;
                if (p.get("style").type == Value::String) e["style"] = p.get("style").text;  // walk, updraft or hole
                if (p.get("height").type == Value::Number) e["height"] = p.get("height").number;
                if (p.get("size").type == Value::Object) e["size"] = p.get("size");
                else if (e.get("style").string() == "updraft") e["size"] = point_value(400, 800, 400);  // a column of wind
                list(s, "entries").array.push_back(e);
                r["added"] = e;
            } else if (what == "chest" || what == "enemy" || what == "pot" || what == "big_pot") {
                Value a;
                a["id"] = item_id;
                for (const auto& v : rv->get("actors").array)  // one placed at the same spot before keeps its id
                    if (v.get("id").string() == item_id) a["id"] = item_id + "-" + std::to_string(rv->get("actors").array.size() + 1);
                a["actor"] = what == "enemy" ? (p.get("actor").type == Value::String ? p.get("actor").text : std::string("bokoblin")) : what;
                if (p.get("variant").type == Value::String) a["variant"] = p.get("variant").text;
                if (what == "enemy") {  // an Armos's, a Peahat's or a Wizzrobe's own fields, as the manifest has them
                    for (const char* k : {"wake_radius", "wakes_on_switch", "notice_m", "notice_height_m", "leash_m", "appears_on_switch",
                                          "path_closed", "sight_m",               // a patrolling Bokoblin's
                                          "caught", "sets", "stops_on", "operator",  // a searchlight's (mod_stages_actors.h); an enemy's defeat switch
                                          "group",                               // an enemy's group (an enemies_dead_switch or an earth shutter waits for it)
                                          "time"})                               // by day or by night only (the game's layers)
                        if (p.get(k).type != Value::Null) a[k] = p.get(k);
                    if (p.get("path_points").type != Value::Null) a["path"] = p.get("path_points");  // (an MCP "path" names a file)
                    if (p.get("health").type != Value::Null) a["health"] = p.get("health");          // its own values over the game's
                    if (p.get("speed").type == Value::Number) a["speed"] = p.get("speed");
                }
                if (what == "chest") {
                    a["item"] = p.get("item").type == Value::String ? p.get("item").text : std::string("small_key");
                    for (const char* k : {"appears_on_switch", "locked_until_switch", "appears_when_enemies_dead"})
                        if (p.get(k).type != Value::Null) a[k] = p.get(k);
                }
                if ((what == "pot" || what == "big_pot") && p.get("drops").type != Value::Null) a["drops"] = p.get("drops");
                if (what != "chest" && p.get("time").type != Value::Null) a["time"] = p.get("time");  // the pots' too
                // a chest or pot 1.5 m in front of Link, facing him (he opens a chest from its front); an enemy 3 m
                const double ahead = what == "enemy" ? 300 : 150;
                a["position"] = point_value(place.position.x + std::sin(yaw * 3.14159265358979 / 180) * (exact ? 0 : ahead), place.position.y,
                                            place.position.z + std::cos(yaw * 3.14159265358979 / 180) * (exact ? 0 : ahead));
                a["angle"] = face(180);
                if (a.get("actor").string() == "searchlight" && !exact) {  // the lamp 25 m above where Link stands; its spot sweeps the path
                    a["position"] = point_value(place.position.x, place.position.y + 2500, place.position.z);
                    r["note"] = "the lamp is 25 m above Link: move it onto a tower; its spot sweeps path_points at night (16:00 to 4:00)";
                }
                list(*rv, "actors").array.push_back(a);
                r["added"] = a;
            } else if (what == "lava" || what == "heat_shimmer") {
                // the game's lava floor where Link stands (its surface at his feet: model the room's col_lava there),
                // turned his way, `size` x and z (default 10 m square); the heat haze over it
                Value a;
                a["id"] = p.get("id").type == Value::String ? p.get("id").text : what == "lava" ? std::string("lava") : std::string("heat");
                for (const auto& v : rv->get("actors").array)
                    if (v.get("id").string() == a.get("id").string()) a["id"] = a.get("id").string() + "-" + std::to_string(rv->get("actors").array.size() + 1);
                a["actor"] = what;
                a["position"] = point_value(place.position.x, place.position.y, place.position.z);
                if (what == "lava") {
                    Value size;
                    size["x"] = p.get("size").get("x").type == Value::Number ? p.get("size").get("x").number : 1000.0;
                    size["z"] = p.get("size").get("z").type == Value::Number ? p.get("size").get("z").number : 1000.0;
                    for (const char* k : {"x", "z"})
                        if (!(size.get(k).number >= mod_stages::kLavaStep && size.get(k).number <= 255 * mod_stages::kLavaStep))
                            return w = "lava's size is {\"x\", \"z\"}, 100 to 25500 game units each", false;
                    a["size"] = size;
                    a["angle"] = std::round(yaw);
                    r["note"] = "the lava's picture: give the room's model a col_lava surface at this height (its floor around it a little higher) and Rebuild";
                }
                list(*rv, "actors").array.push_back(a);
                r["added"] = a;
            } else if (mod_stages::decor_kind(what)) {
                // the game's decorative props and ambient effects (docs/mod-stages.md "Decorations and ambient effects"):
                // a prop 1.5 m in front of Link, facing him; an ambient effect where he stands. Its variant and fields as given
                const std::string variant = p.get("variant").string();
                if (!mod_stages::decor_variant(what, variant))
                    return w = "a " + what + " needs \"variant\": " + mod_stages::decor_variant_names(what), false;
                Value a;
                a["id"] = item_id;
                for (const auto& v : rv->get("actors").array)
                    if (v.get("id").string() == item_id) a["id"] = item_id + "-" + std::to_string(rv->get("actors").array.size() + 1);
                a["actor"] = what;
                a["variant"] = variant;
                const bool here = what == "ambient";
                const double ahead = here ? 0 : 150;
                a["position"] = point_value(place.position.x + std::sin(yaw * 3.14159265358979 / 180) * (exact ? 0 : ahead), place.position.y,
                                            place.position.z + std::cos(yaw * 3.14159265358979 / 180) * (exact ? 0 : ahead));
                if (!here) a["angle"] = face(180);
                for (const char* k : {"scale", "radius_m", "height_m", "width_m", "count", "drops", "time"})
                    if (p.get(k).type != Value::Null) a[k] = p.get(k);
                list(*rv, "actors").array.push_back(a);
                r["added"] = a;
                if (mod_stages::decor_weather(variant)) r["note"] = "the area is a cylinder from Link's feet up: radius_m and height_m (default 10 m each)";
            } else if (mod_stages::moving_kind(what)) {
                // the moving platforms and traps (docs/mod-stages.md "Moving platforms and traps"): where Link stands (a
                // platform, elevator, rotating floor, spikes or spike wall under or at him), a blade trap or a Beamos 3 m in
                // front of him, facing him. A moving platform without "path_points" goes 5 m ahead and back; a blade trap
                // without "to" rushes 6 m to his left and right
                Value a;
                a["id"] = item_id;
                for (const auto& v : rv->get("actors").array)
                    if (v.get("id").string() == item_id) a["id"] = item_id + "-" + std::to_string(rv->get("actors").array.size() + 1);
                a["actor"] = what;
                const double rad = yaw * 3.14159265358979 / 180, sx = std::sin(rad), cz = std::cos(rad);
                const bool ahead = what == "blade_trap" || what == "beamos";
                const double d = ahead && !exact ? 300 : 0;
                const double x = place.position.x + sx * d, y = place.position.y, z = place.position.z + cz * d;
                a["position"] = point_value(x, y, z);
                if (what != "moving_platform") a["angle"] = face(ahead ? 180 : 0);
                if (what == "moving_platform") {
                    if (p.get("path_points").type != Value::Null) a["path"] = p.get("path_points");
                    else {
                        Value path;
                        path.type = Value::Array;
                        path.array.push_back(point_value(std::round(x + sx * 500), y, std::round(z + cz * 500)));
                        a["path"] = path;
                    }
                }
                if (what == "blade_trap" && p.get("to").type == Value::Null) {
                    a["position"] = point_value(std::round(x - cz * 600), y, std::round(z + sx * 600));
                    a["to"] = point_value(std::round(x + cz * 600), y, std::round(z - sx * 600));
                }
                for (const char* k : {"switch", "speed", "loop", "smooth", "dwell_s", "starts", "axis", "to", "range_m", "sound"})
                    if (p.get(k).type != Value::Null) a[k] = p.get(k);
                list(*rv, "actors").array.push_back(a);
                r["added"] = a;
                if (what == "moving_platform" || what == "elevator" || what == "rotating_platform")
                    r["note"] = "Link rides it from its first move: give the room's model no floor where it moves (an elevator rises 7.5 m from here)";
            } else if (mod_stages::puzzle_kind(what)) {
                // the puzzle kit and the decoration (docs/mod-stages.md "Switches and puzzles"): a switch, torch, fire or
                // flame 1.5 m in front of Link, facing him; an AND, an area switch or a light where he stands. Its fields
                // (sets, inputs, seconds, ...) as given
                Value a;
                a["id"] = item_id;
                for (const auto& v : rv->get("actors").array)
                    if (v.get("id").string() == item_id) a["id"] = item_id + "-" + std::to_string(rv->get("actors").array.size() + 1);
                a["actor"] = what;
                const bool here = what == "and_switch" || what == "area_switch" || what == "light" || what == "enemies_dead_switch";
                const double ahead = here ? 0 : 150;
                a["position"] = point_value(place.position.x + std::sin(yaw * 3.14159265358979 / 180) * (exact ? 0 : ahead), place.position.y,
                                            place.position.z + std::cos(yaw * 3.14159265358979 / 180) * (exact ? 0 : ahead));
                if (!here) a["angle"] = face(180);
                for (const char* k : {"sets", "seconds", "hold", "camera", "weight", "stays_down", "style", "lit", "inputs", "mode", "radius", "height", "once", "timing", "brightness", "group", "time"})
                    if (p.get(k).type != Value::Null) a[k] = p.get(k);
                list(*rv, "actors").array.push_back(a);
                r["added"] = a;
                if (what == "and_switch") r["note"] = "an AND runs only while its room is loaded: keep it in the room where its result is needed";
            } else if (mod_stages::gate_kind(what)) {
                // a gate that opens on a switch with the game's camera shot (docs/mod-stages.md "Gates and camera shots"):
                // 3 m ahead of Link, its front (the side the shot looks from) towards him; its fields as given
                // an earth shutter's own mode, no switch: true (its room's enemies) or a group's name
                const bool enemies = p.get("opens_when_enemies_dead").boolean || p.get("opens_when_enemies_dead").type == Value::String;
                if (p.get("switch").type == Value::Null && !enemies) return w = "a " + what + " needs \"switch\": the switch that opens it (an earth shutter can open when the room's enemies are dead instead: \"opens_when_enemies_dead\")", false;
                Value a;
                a["id"] = item_id;
                for (const auto& v : rv->get("actors").array)
                    if (v.get("id").string() == item_id) a["id"] = item_id + "-" + std::to_string(rv->get("actors").array.size() + 1);
                a["actor"] = what;
                const double ahead = 300;
                a["position"] = point_value(place.position.x + std::sin(yaw * 3.14159265358979 / 180) * (exact ? 0 : ahead), place.position.y,
                                            place.position.z + std::cos(yaw * 3.14159265358979 / 180) * (exact ? 0 : ahead));
                a["angle"] = face(180);
                for (const char* k : {"variant", "switch", "camera", "cutscene", "length_m", "tall", "opens_when_enemies_dead"})
                    if (p.get(k).type != Value::Null && !(enemies && std::string(k) == "switch")) a[k] = p.get(k);
                list(*rv, "actors").array.push_back(a);
                r["added"] = a;
                if (what == "light_bridge") r["note"] = "the bridge's camera shot plays once per save file, as the game's (it shares the Tower of the Gods' bridge flag)";
            } else
                return w = "\"what\" is spawn, exit, door, warp, checkpoint, entry, chest, enemy, pot, big_pot, lava, heat_shimmer, crystal_switch, floor_switch, torch, "
                           "light, and_switch, area_switch, enemies_dead_switch, fire, lava_flame, decoration, ambient, moving_platform, elevator, rotating_platform, floor_spikes, "
                           "blade_trap, spike_wall, beamos, shutter, big_gate, drop_ladder, rising_stairs or light_bridge", false;
            return true;
        });
        return r;
    }
    if (command == "import_ground") {
        Package* pkg = package(p, why);
        if (!pkg) return r;
        if (pkg->dir.empty()) return why = "the mod has no package folder", r;
        const fs::path from = fs::u8path(text(p, "file"));
        const auto bytes = read_bytes(from, 16u << 20);
        if (bytes.size() < 20 || std::memcmp(bytes.data(), "glTF", 4) != 0) return why = "\"file\" is a .glb (glTF 2.0) file of up to 16 MiB", r;
        std::string as = text(p, "as");
        if (as.empty()) {
            std::string stem;
            for (char c : from.stem().string()) stem += (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_') ? c : '-';
            as = "assets/" + (stem.empty() ? std::string("room") : stem.substr(0, 60)) + ".glb";
        }
        if (!ground_path(as)) return why = "\"as\" is a .glb path in the package (assets/hall.glb)", r;
        const fs::path to = fs::u8path(pkg->dir) / fs::u8path(as);
        std::error_code ec;
        if (fs::exists(to, ec)) {
            const auto old = read_bytes(to, 16u << 20);
            if (old != bytes && !p.get("confirm").boolean) return why = "the package has a different " + as + ": \"confirm\": true replaces it", r;
        }
        fs::create_directories(to.parent_path(), ec);
        {
            std::ofstream out(to, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
            if (!out) return why = "cannot write " + as + " into the package", r;
        }
        mod_stages::GlbFacts facts;
        r["ground"] = as;
        r["bytes"] = double(bytes.size());
        if (mod_stages::glb_facts(bytes, facts)) {
            r["visible_parts"] = double(facts.visible_primitives);
            r["parts_without_uvs"] = double(facts.without_uvs);
            Value& mats = r["materials"];
            mats.type = Value::Array;
            for (const auto& m : facts.materials) mats.array.push_back(Value(m));
        }
        r["next"] = "add_stage or add_room with \"ground\": \"" + as + "\" (or rebuild_stage when a room uses it already)";
        ok = true;
        return r;
    }
    if (command == "import_texture") {
        // a picture for a room's "textures" or "extra_materials" (stage_builder.py override_textures): the size rules are the builder's
        Package* pkg = package(p, why);
        if (!pkg) return r;
        if (pkg->dir.empty()) return why = "the mod has no package folder", r;
        const fs::path from = fs::u8path(text(p, "file"));
        const auto bytes = read_bytes(from, guestmods::hud::kMaxRoomPictureFile);
        static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
        if (bytes.size() < 33 || std::memcmp(bytes.data(), sig, 8) != 0 || std::memcmp(bytes.data() + 12, "IHDR", 4) != 0)
            return why = "\"file\" is a .png file of up to 32 MiB", r;
        auto be32 = [&](size_t o) { return (uint32_t(bytes[o]) << 24) | (uint32_t(bytes[o + 1]) << 16) | (uint32_t(bytes[o + 2]) << 8) | bytes[o + 3]; };
        const uint32_t width = be32(16), height = be32(20);
        const uint8_t depth = bytes[24], colour = bytes[25], interlace = bytes[28];
        if (depth != 8 || (colour != 2 && colour != 6) || interlace) return why = "the picture must be an 8-bit RGB or RGBA PNG without interlacing", r;
        // up to 1024 a side as it is, 4096 packed (packed_textures): the room's check says which
        if (width < 64 || width > picture_packer::kMaxSide || width % 64 || height < 8 || height > picture_packer::kMaxSide || height % 8)
            return why = "the picture is " + std::to_string(width) + " x " + std::to_string(height) + ": it must be 64..4096 wide (a multiple of 64) and 8..4096 high (a multiple of 8; above 1024 only packed)", r;
        std::string as = text(p, "as");
        if (as.empty()) {
            std::string stem;
            for (char c : from.stem().string()) stem += (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_') ? c : '-';
            as = "assets/" + (stem.empty() ? std::string("texture") : stem.substr(0, 60)) + ".png";
        }
        if (!mod_stages::package_png(as)) return why = "\"as\" is a .png path in the package (assets/ice.png)", r;
        const fs::path to = fs::u8path(pkg->dir) / fs::u8path(as);
        std::error_code ec;
        if (fs::exists(to, ec)) {
            const auto old = read_bytes(to, guestmods::hud::kMaxRoomPictureFile);
            if (old != bytes && !p.get("confirm").boolean) return why = "the package has a different " + as + ": \"confirm\": true replaces it", r;
        }
        fs::create_directories(to.parent_path(), ec);
        {
            std::ofstream out(to, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
            if (!out) return why = "cannot write " + as + " into the package", r;
        }
        r["texture"] = as;
        r["width"] = double(width);
        r["height"] = double(height);
        r["next"] = "set_stage_field rooms/<n>/textures {\"<kit texture>\": \"" + as + "\"} (list_kit_materials names a kit room's textures), or for a surface of its own "
                    "rooms/<n>/extra_materials {\"<new material>\": {\"from\": \"<kit material>\", \"textures\": {\"<kit texture>\": \"" + as + "\"}}}, then rebuild_stage";
        ok = true;
        return r;
    }
    if (command == "notebook_page") {
        if (!host_) return why = "the game is not running", r;
        const bool open = p.get("open").type == Value::Bool ? p.get("open").boolean : true;
        const bool give = p.get("give").type == Value::Bool && p.get("give").boolean;
        if (!host_->notebook_page(open, give, why)) return r;
        r["requested"] = true;
        r["open"] = open;
        if (open) r["next"] = "screenshot shows the page (the game's log says when it can't open: no notebook in this save, say); notebook_page with open false closes it";
        ok = true;
        return r;
    }
    if (command == "set_package_info") {
        // the package's own name, description, version or author (shown in the mod manager)
        const std::string field = text(p, "field");
        if (field == "story_notebook") {
            // the package's dependency on the Story Notebook: "required" (its story plays only with the notebook
            // and the package waits for it), "optional" (the package plays without it; its quests, letters and
            // story actions come with it) or "none"
            const std::string how = p.get("value").string();
            if (how != "required" && how != "optional" && how != "none") return why = "\"value\" for story_notebook is required, optional or none", r;
            Package* pkg = package(p, why);
            if (!pkg) return r;
            ok = change(*pkg, "Story Notebook " + how, [&](Value& m, std::string&) {
                Value deps;
                deps.type = Value::Array;
                for (const auto& d : m.get("dependencies").array)
                    if (d.get("id").string() != "story-notebook") deps.array.push_back(d);
                if (how != "none") {
                    Value d;
                    d["id"] = std::string("story-notebook");
                    d["minimum_version"] = std::string("0.0.0");
                    if (how == "optional") d["optional"] = true;
                    deps.array.push_back(d);
                }
                if (deps.array.empty()) m.object.erase("dependencies");
                else m["dependencies"] = deps;
                return true;
            }, r, why);
            if (ok) { r["field"] = field; r["next"] = "save_package writes it; the game takes it with its next start"; }
            return r;
        }
        static const std::pair<const char*, size_t> kFields[] = {{"name", 80}, {"description", 1000}, {"version", 32}, {"author", 80}};
        size_t limit = 0;
        for (const auto& [f, n] : kFields) if (field == f) limit = n;
        if (!limit) return why = "\"field\" is name, description, version, author or story_notebook", r;
        if (p.get("value").type != Value::String || p.get("value").text.empty() || p.get("value").text.size() > limit)
            return why = "\"value\": the new " + field + ", text of 1 to " + std::to_string(limit) + " bytes", r;
        if (field == "version") {
            unsigned a, b, c;
            char tail;
            if (std::sscanf(p.get("value").text.c_str(), "%u.%u.%u%c", &a, &b, &c, &tail) != 3) return why = "a version is three numbers: 1.2.0", r;
        }
        Package* pkg = package(p, why);
        if (!pkg) return r;
        ok = change(*pkg, "Package " + field, [&](Value& m, std::string&) { m[field] = p.get("value").text; return true; }, r, why);
        if (ok) { r["field"] = field; r["next"] = "save_package writes it"; }
        return r;
    }
    if (command == "list_kit_materials") {
        if (!host_) return why = "the game is not running", r;
        if (p.get("room").type != Value::Number) return why = "give the kit room: stage and room", r;
        Value got = host_->kit_materials(text(p, "stage"), unsigned(std::max(0.0, p.get("room").number)), why);
        if (!why.empty()) return r;
        r = got;
        r["note"] = "a room's \"materials\" maps your model's material names to these; a texture used only inside part of 0..1 on one axis "
                    "(uv_min, uv_max) is an atlas of several surfaces: keep your texture coordinates inside the surface's band there";
        ok = true;
        return r;
    }
    if (command == "export_glb") {
        // a game room or a game piece as a GLB for Blender, into the player's own exports folder (docs/world-objects.md)
        if (!host_) return why = "the game is not running", r;
        const std::string stage = text(p, "stage"), piece = text(p, "piece");
        const bool room_given = p.get("room").type == Value::Number;
        if (piece.empty() == stage.empty() || (!stage.empty() && !room_given) || (!piece.empty() && room_given))
            return why = "give a room ({\"stage\": \"sea\", \"room\": 44}) or a game piece ({\"piece\": \"outset-house-ladder\"})", r;
        const auto plain = [](const std::string& s, size_t longest, const char* extra) {
            return !s.empty() && s.size() <= longest &&
                   s.find_first_not_of(std::string("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789") + extra) == std::string::npos;
        };
        if (!stage.empty() && (!plain(stage, 8, "_") || p.get("room").number < 0 || p.get("room").number > 63 || p.get("room").number != std::floor(p.get("room").number)))
            return why = "a room is a stage of the game and a room number (0..63)", r;
        if (!piece.empty() && !plain(piece, 32, "-")) return why = "\"piece\" is a game piece id (list_game_objects)", r;
        Value request;
        request["stage"] = stage;
        if (room_given) request["room"] = p.get("room").number;
        request["piece"] = piece;
        std::string name = text(p, "name");
        if (name.empty()) name = piece.empty() ? stage + "_room" + std::to_string(int(p.get("room").number)) : piece;
        if (!plain(name, 64, "_-")) return why = "\"name\": the file's name without .glb, letters, digits, _ and - (it goes into your exports folder)", r;
        request["name"] = name;
        request["collision"] = p.get("collision").type == Value::Bool && p.get("collision").boolean;
        request["actors"] = p.get("actors").type == Value::Bool && p.get("actors").boolean;
        if (request.get("actors").boolean && !piece.empty()) return why = "\"actors\" is for a room", r;
        if (p.get("max_texture").type == Value::Number) {
            const double m = p.get("max_texture").number;
            if (m != 128 && m != 256 && m != 512 && m != 1024 && m != 2048) return why = "\"max_texture\" is 128, 256, 512, 1024 or 2048", r;
            request["max_texture"] = m;
        }
        Value got = host_->export_glb(request, why);
        if (!why.empty()) return r;
        r = got;
        r["note"] = "your own copy of the game's models and textures, for reference in Blender (scale, style, material names): "
                    "never share it or put it into a mod. Build original geometry; a material's name is the kit material to use.";
        ok = true;
        return r;
    }
    if (command == "list_stage_templates") {
        if (!host_) return why = "the game is not running", r;
        const Value all = host_->stage_templates(why);
        if (!why.empty()) return r;
        const std::string door = text(p, "door");
        if (!door.empty() && door != "knob" && door != "boss" && door != "small_key" && door != "shutter")
            return why = "\"door\" is knob, boss, small_key or shutter", r;
        Value& list = r["templates"];
        list.type = Value::Array;
        for (const auto& t : all.array) {
            if (p.get("sky").type == Value::Bool && t.get("sky").boolean != p.get("sky").boolean) continue;
            if (!door.empty() && std::none_of(t.get("doors").array.begin(), t.get("doors").array.end(), [&](const Value& d) { return d.string() == door; })) continue;
            list.array.push_back(t);
        }
        r["note"] = "a template gives the stage its light, sky, camera and door models; a room's kit ({stage, room}) can be any room listed here. "
                    "With a sky, the stage's open-air rooms show it (an enclosed model hides it).";
        ok = true;
        return r;
    }
    if (command == "get_stage") {
        // editor gap 3: one stage as the manifest declares it, every element with the path set_stage_field takes
        // (rooms/0/actors/2, doors/1, ...), each room's ground bounds, and whether the stage passes its checks now
        Package* pkg = package(p, why);
        if (!pkg) return r;
        const std::string id = text(p, "stage");
        Value* sv = stage_by_id(pkg->manifest, id);
        if (!sv) return why = "no stage \"" + id + "\" in " + pkg->mod + " (list_stages)", r;
        r["stage"] = *sv;
        Value& items = r["elements"];
        items.type = Value::Array;
        auto item = [&](const std::string& path, const std::string& kind, const Value& v) {
            Value e;
            e["path"] = path;
            e["kind"] = kind;
            for (const char* k : {"id", "actor", "variant", "item", "lock", "position", "angle", "rooms", "room", "point", "to", "switch", "sets"})
                if (v.get(k).type != Value::Null) e[k] = v.get(k);
            items.array.push_back(e);
        };
        Value& rooms = r["rooms"];
        rooms.type = Value::Array;
        for (size_t ri = 0; ri < sv->get("rooms").array.size(); ++ri) {
            const Value& room = sv->get("rooms").array[ri];
            const std::string base = "rooms/" + std::to_string(ri);
            Value rv;
            rv["index"] = double(ri);
            rv["room"] = room.get("room");
            rv["ground"] = room.get("ground");
            const std::string ground = room.get("ground").string();
            double lo[3], hi[3];
            if (ground == "kit") rv["bounds_note"] = "a game room as it is (kit): its bounds are the game's";
            else if (!pkg->dir.empty() && ground_path(ground)) {
                const auto bytes = read_bytes(fs::path(pkg->dir) / ground, 16u << 20);
                if (!bytes.empty() && glb_bounds(bytes, lo, hi)) {
                    rv["bounds"]["min"] = point_value(lo[0], lo[1], lo[2]);
                    rv["bounds"]["max"] = point_value(hi[0], hi[1], hi[2]);
                } else rv["bounds_note"] = "the ground model can't be read (" + ground + ")";
            }
            rooms.array.push_back(rv);
            for (const char* list : {"spawns", "actors", "exits", "cameras"})
                for (size_t i = 0; i < room.get(list).array.size(); ++i) {
                    std::string kind = list;
                    kind.pop_back();
                    item(base + "/" + list + "/" + std::to_string(i), kind, room.get(list).array[i]);
                }
        }
        for (const char* list : {"doors", "joins", "entries", "warps"})
            for (size_t i = 0; i < sv->get(list).array.size(); ++i) {
                std::string kind = list;
                kind.pop_back();
                if (kind == "entrie") kind = "entry";
                item(std::string(list) + "/" + std::to_string(i), kind, sv->get(list).array[i]);
            }
        std::vector<mod_stages::Stage> parsed;
        std::string w;
        r["valid"] = mod_stages::parse(pkg->manifest, parsed, w);
        if (!w.empty()) r["problem"] = w;
        ok = true;
        return r;
    }
    if (command == "list_stages") {
        Package* pkg = package(p, why);
        if (!pkg) return r;
        std::vector<mod_stages::Stage> stages;
        // editor gap 3: a stage mid-build (a room nothing leads to yet, say) doesn't hide the others: each stage is
        // read on its own when the whole fails, and the one that fails is listed with its problem
        std::vector<Value> broken;
        std::string whole;
        if (!mod_stages::parse(pkg->manifest, stages, whole)) {
            stages.clear();
            for (const auto& one : pkg->manifest.get("stages").array) {
                Value m = pkg->manifest;
                m["stages"].array = {one};
                std::vector<mod_stages::Stage> st;
                std::string w;
                if (mod_stages::parse(m, st, w) && st.size() == 1) {
                    stages.push_back(st[0]);
                    continue;
                }
                Value b;
                b["id"] = one.get("id");
                b["valid"] = false;
                b["problem"] = w.empty() ? whole : w;
                b["rooms"] = double(one.get("rooms").array.size());
                b["doors"] = double(one.get("doors").array.size());
                b["note"] = "get_stage shows it with every element's path";
                broken.push_back(b);
            }
            r["problem"] = whole;
        }
        std::vector<Host::ModStage> built;
        if (host_) built = host_->mod_stages();
        Value& list = r["stages"];
        list.type = Value::Array;
        for (const auto& b : broken) list.array.push_back(b);
        for (const auto& s : stages) {
            Value v;
            v["id"] = s.id;
            v["valid"] = true;
            v["template"] = s.template_stage;
            v["kind"] = s.kind;
            v["map"] = s.map;
            v["save_group"] = s.save_group;
            if (!s.lights.empty()) {  // the named lights rooms share ("lights", docs/mod-stages.md "Light")
                Value& names = v["lights"];
                names.type = Value::Array;
                for (const auto& [k, l] : s.lights) names.array.push_back(Value(k));
            }
            for (const auto& b : built)
                if (b.mod == pkg->mod && b.id == s.id) v["built"] = true, v["game_name"] = b.name;
            if (v.get("built").type == Value::Null) v["built"] = false;
            Value& rooms = v["rooms"];
            rooms.type = Value::Array;
            for (const auto& room : s.rooms) {
                Value rv;
                rv["room"] = double(room.room);
                rv["ground"] = room.kit_ground ? std::string("kit") : room.ground;
                rv["kit"] = (room.kit_stage.empty() ? s.template_stage : room.kit_stage) + " room " + std::to_string(room.kit);
                rv["floor"] = double(room.floor);
                if (!room.light_name.empty()) rv["light"] = room.light_name;  // one of the stage's named lights
                else if (!room.light.empty()) rv["light"] = std::string("own");
                Value& spawns = rv["spawns"];
                spawns.type = Value::Array;
                for (const auto& sp : room.spawns) spawns.array.push_back(Value(double(sp.point)));
                rv["exits"] = double(room.exits.size());
                rv["cameras"] = double(room.cameras.size());
                rv["actors"] = double(room.actors.size());
                // the ground model's material names the room maps, and the game's collision attributes given to some
                // ("surfaces": set_stage_field rooms/<n>/surfaces/<material>)
                Value& names = rv["materials"];
                names.type = Value::Array;
                for (const auto& [k, kit] : room.materials) names.array.push_back(Value(k));
                Value& sf = rv["surfaces"];
                sf.type = Value::Object;
                for (const auto& [k, x] : room.surfaces) sf[k] = mod_stages::surface_value(x);
                rooms.array.push_back(rv);
            }
            v["doors"] = double(s.doors.size());
            v["entries"] = double(s.entries.size());
            // the stage's switches by name and number, and its puzzle pieces by kind
            Value& sws = v["switches"];
            sws.type = Value::Object;
            for (const auto& [n, no] : s.switches) sws[n] = double(no);
            // the switches the game sets itself (doors, enemies), by number: set_stage_switch takes them too
            Value& game = v["game_switches"];
            game.type = Value::Array;
            for (const auto& g : mod_stages::game_switches(s)) {
                Value gv;
                gv["switch"] = double(g.number);
                gv["field"] = g.owner;
                gv["what"] = g.what;
                game.array.push_back(gv);
            }
            Value& kit = v["puzzle"];
            kit.type = Value::Object;
            for (const auto& room : s.rooms)
                for (const auto& a : room.actors)
                    if (mod_stages::puzzle_kind(a.actor) || mod_stages::gate_kind(a.actor) || (a.actor == "chest" && (a.puzzle.appears_on.given() || a.puzzle.locked_until.given() || a.puzzle.enemies)))
                        kit[a.actor == "chest" ? std::string("switch_chest") : a.actor] = kit.get(a.actor == "chest" ? "switch_chest" : a.actor).number + 1;
            for (const auto& d : s.doors)
                if (d.lock == "enemies" || d.lock == "sealed" || d.lock == "shutter" || d.back.given())
                    kit[d.back.given() ? std::string("back_bars_door") : d.lock + "_door"] = kit.get(d.back.given() ? "back_bars_door" : d.lock + "_door").number + 1;
            v["warp"] = "warp with {\"stage\": \"stage:" + pkg->mod + "/" + s.id + "\", \"room\": 0, \"point\": " +
                        (s.rooms.empty() || s.rooms[0].spawns.empty() ? std::string("0") : std::to_string(s.rooms[0].spawns[0].point)) + "}";
            list.array.push_back(v);
        }
        ok = true;
        return r;
    }
    if (command == "add_stage") {
        Package* pkg = package(p, why);
        if (!pkg) return r;
        const std::string id = text(p, "id"), ground = text(p, "ground");
        if (!ground_path(ground)) return why = "\"ground\" is a .glb file in the package (a path such as assets/hall.glb)", r;
        ok = change(*pkg, "Add stage " + id, [&](Value& m, std::string& w) {
            if (stage_by_id(m, id)) return w = "the package has a stage \"" + id + "\" already", false;
            Value s;
            s["id"] = id;
            s["template"] = p.get("template").type == Value::String ? p.get("template").text : std::string("Cave01");
            s["kind"] = p.get("kind").type == Value::String ? p.get("kind").text : std::string("dungeon");
            if (p.get("music_like").type == Value::String) s["music_like"] = p.get("music_like").text;
            if (p.get("title").type == Value::String) s["map"]["title"] = p.get("title").text;
            // editor MCP gap 7 (a sky island's black sky at night): the light of a place of the game, through the day
            if (p.get("light").type == Value::Object) s["light"] = p.get("light");
            else
                r["light_note"] = "the stage is lit as its template is (" + s.get("template").string() +
                                  ": its own colour sets and sky colours, often dark at night or inside); for a place in the open lit as the "
                                  "sea is through the day, give \"light\": {\"stage\": \"sea\", \"room\": 44} (or set_stage_field light)";
            if (p.get("entrance").type == Value::Object) s["entrance"] = p.get("entrance");
            else {
                s["entrance"]["stage"] = "sea";
                s["entrance"]["room"] = 34.0;
                s["entrance"]["point"] = 1.0;
                r["entrance_note"] = "the entrance (where a save made in the stage continues without the package) is sea room 34 point 1: set it with set_stage_field";
            }
            Value room;
            room["room"] = 0.0;
            // a room of the template (its number), or {stage, room} of any stage, as add_room takes it
            if (p.get("kit").type == Value::Object) room["kit"] = p.get("kit");
            else room["kit"] = p.get("kit").type == Value::Number ? p.get("kit").number : 0.0;
            room["ground"] = ground;
            if (p.get("materials").type == Value::Object) room["materials"] = p.get("materials");
            if (p.get("material").type == Value::String) room["material"] = p.get("material").text;
            Value spawn;
            spawn_for(*pkg, ground, spawn, 0);
            room["spawns"].type = Value::Array;
            room["spawns"].array.push_back(spawn);
            s["rooms"].type = Value::Array;
            s["rooms"].array.push_back(room);
            if (p.get("entry").type == Value::Object) {
                Value e = p.get("entry");
                if (e.get("id").type == Value::Null) e["id"] = "way-in";
                if (e.get("size").type == Value::Null) e["size"] = point_value(200, 200, 200);
                if (e.get("to").type == Value::Null) e["to"]["room"] = 0.0, e["to"]["point"] = 0.0;
                s["entries"].type = Value::Array;
                s["entries"].array.push_back(e);
            }
            m["stages"].type = Value::Array;
            m["stages"].array.push_back(s);
            return true;
        }, r, why);
        if (ok) {
            r["stage"] = id;
            r["next"] = "rebuild_stage, then warp with {\"stage\": \"stage:" + pkg->mod + "/" + id + "\", \"room\": 0, \"point\": 0}";
        }
        return r;
    }
    if (command == "add_room") {
        const bool kit = text(p, "ground") == "kit";
        const std::string ground = text(p, "ground");
        if (!kit && !ground_path(ground)) return why = "\"ground\" is a .glb file in the package, or \"kit\" (the kit room as it is)", r;
        Package* pkg = package(p, why);
        if (!pkg) return r;
        stage_edit("Add a room", [&](Value&, Value& s, std::string& w) {
            Value& rooms = s["rooms"];
            const unsigned number = unsigned(rooms.array.size());
            unsigned point = 0;  // the next free spawn point of the stage
            for (const auto& room : rooms.array)
                for (const auto& sp : room.get("spawns").array) point = std::max(point, unsigned(sp.get("point").number) + 1);
            Value room;
            room["room"] = double(number);
            room["ground"] = ground;
            if (p.get("kit").type != Value::Null) room["kit"] = p.get("kit");
            else if (kit) return w = "a kit room as it is needs \"kit\" (a room number of the template, or {\"stage\", \"room\"})", false;
            if (p.get("floor").type == Value::Number) room["floor"] = p.get("floor").number;
            if (p.get("materials").type == Value::Object) room["materials"] = p.get("materials");
            if (p.get("material").type == Value::String) room["material"] = p.get("material").text;
            Value spawn;
            if (kit && p.get("spawn").type != Value::Object) return w = "a kit room needs \"spawn\" (a position on its floor)", false;
            spawn_for(*pkg, kit ? std::string() : ground, spawn, point);
            room["spawns"].type = Value::Array;
            room["spawns"].array.push_back(spawn);
            rooms.array.push_back(room);
            r["room"] = double(number);
            r["note"] = "join it to a room with a door (set_stage_field \"doors\") or an open passage (\"joins\"): Check refuses a room nothing leads to";
            return true;
        });
        return r;
    }
    if (command == "set_stage_field") {
        const std::string field = text(p, "field");
        if (field.empty()) return why = "\"field\": the field's path in the stage, such as map, entrance, light, lights, doors, joins, entries, warps, rooms/1/exits, rooms/0/actors, rooms/2/light", r;
        stage_edit("Set " + field, [&](Value&, Value& s, std::string& w) {
            // walk "a/b/3/c": object keys and list indices; the last part is set (or removed with null)
            std::vector<std::string> parts;
            for (size_t at = 0; at <= field.size();) {
                const size_t end = field.find('/', at);
                parts.push_back(field.substr(at, end == std::string::npos ? std::string::npos : end - at));
                if (end == std::string::npos) break;
                at = end + 1;
            }
            if (parts.empty() || parts.front() == "id") return w = "a stage's id can't be changed (its saves are kept by it)", false;
            Value* at = &s;
            for (size_t i = 0; i + 1 < parts.size(); ++i) {
                const std::string& k = parts[i];
                if (at->type == Value::Array) {
                    char* end = nullptr;
                    const unsigned long n = std::strtoul(k.c_str(), &end, 10);
                    if (k.empty() || *end || n >= at->array.size()) return w = "\"" + field + "\": no item " + k, false;
                    at = &at->array[n];
                } else if (at->type == Value::Object) {
                    if (!at->object.count(k)) {
                        // a list or object the stage doesn't have yet: "doors/0" starts the stage's doors, "rooms/0/water/level"
                        // its room's water (setting a value only; removing from nothing is an error)
                        const std::string& next = parts[i + 1];
                        const bool index = !next.empty() && std::all_of(next.begin(), next.end(), [](char c) { return c >= '0' && c <= '9'; });
                        if (p.get("value").type == Value::Null || (index && next != "0")) return w = "\"" + field + "\": no field " + k, false;
                        (*at)[k].type = index ? Value::Array : Value::Object;
                    }
                    at = &(*at)[k];
                } else
                    return w = "\"" + field + "\": " + k + " is not a list or an object", false;
            }
            const std::string& last = parts.back();
            const Value& value = p.get("value");
            if (at->type == Value::Array) {
                char* end = nullptr;
                const unsigned long n = std::strtoul(last.c_str(), &end, 10);
                if (last.empty() || *end || n > at->array.size()) return w = "\"" + field + "\": no item " + last, false;
                if (value.type == Value::Null) {
                    if (n == at->array.size()) return w = "\"" + field + "\": no item " + last, false;
                    at->array.erase(at->array.begin() + std::ptrdiff_t(n));
                } else if (n == at->array.size())
                    at->array.push_back(value);  // one past the end adds
                else
                    at->array[n] = value;
                return true;
            }
            if (at->type != Value::Object) return w = "\"" + field + "\": its parent is not an object", false;
            if (value.type == Value::Null) at->object.erase(last);
            else (*at)[last] = value;
            return true;
        });
        return r;
    }
    if (command == "remove_stage") {
        Package* pkg = package(p, why);
        if (!pkg) return r;
        const std::string id = text(p, "stage");
        ok = change(*pkg, "Remove stage " + id, [&](Value& m, std::string& w) {
            auto& list = m["stages"].array;
            const auto it = std::find_if(list.begin(), list.end(), [&](const Value& v) { return v.get("id").string() == id; });
            if (it == list.end()) return w = "no stage \"" + id + "\"", false;
            list.erase(it);
            if (list.empty()) m.object.erase("stages");
            return true;
        }, r, why);
        return r;
    }
    if (command == "check_stage") {
        Package* pkg = package(p, why);
        if (!pkg) return r;
        const std::string only = text(p, "stage");
        r["problems"] = stage_problems(*pkg, only);
        unsigned errors = 0;
        for (const auto& v : r.get("problems").array) errors += v.get("severity").string() == "error";
        r["errors"] = double(errors);
        r["warnings"] = double(r.get("problems").array.size() - errors);
        // what each room's actors take of its budget and of the budget of the rooms loaded with it (room_actor_budget.h)
        if (std::vector<mod_stages::Stage> stages; mod_stages::parse(pkg->manifest, stages, why)) {
            Value& rooms = r["room_actors"];
            rooms.type = Value::Array;
            for (const auto& s : stages) {
                if (!only.empty() && s.id != only) continue;
                for (const auto& room : s.rooms) {
                    room_budget::Room use;
                    use.limit = room_budget::kRoomPoints;
                    unsigned decorations = 0, loaded = 0;
                    room_budget::Shared shared;  // what the rooms loaded with it take of the game's heaps and tables
                    for (const auto& a : room.actors) mod_stages::decor_kind(a.actor) ? void(++decorations) : use.add(a.actor);
                    for (const unsigned n : mod_stages::loaded_rooms(s, room.room))
                        for (const auto& o : s.rooms)
                            if (o.room == n) {
                                loaded += mod_stages::shared_points(o);
                                for (const auto& a : o.actors) {
                                    unsigned times = 1;
                                    const auto c = mod_stages::shared_cost(a, times);
                                    shared.add(c, times);
                                }
                            }
                    Value v;
                    v["stage"] = s.id;
                    v["room"] = double(room.room);
                    v["points"] = double(use.total);
                    v["points_max"] = double(room_budget::kRoomPoints);
                    v["decorations"] = double(decorations);
                    v["decorations_max"] = double(mod_stages::kMaxRoomDecorations);
                    v["loaded_points"] = double(loaded);
                    // the rooms loaded together, against the limits the stage is refused above (room_actor_budget.h Shared)
                    Value& l = v["loaded_use"];
                    l["actor_heap_kib"] = std::round(shared.use.heap), l["actor_heap_max_kib"] = room_budget::kHeapKiB;
                    l["object_heap_kib"] = std::round(shared.use.object), l["object_heap_max_kib"] = room_budget::kObjectKiB;
                    l["attack_shapes"] = double(shared.use.attack), l["attack_shapes_max"] = double(room_budget::kAttack);
                    l["targets"] = double(shared.use.target), l["targets_max"] = double(room_budget::kTarget);
                    l["bodies"] = double(shared.use.body), l["bodies_max"] = double(room_budget::kBody);
                    l["colliders"] = double(shared.use.colliders), l["colliders_max"] = double(room_budget::kColliders);
                    l["collision_models"] = double(shared.use.collision), l["collision_models_max"] = double(room_budget::kCollision);
                    l["lights"] = double(shared.use.lights), l["lights_max"] = double(room_budget::kLights);
                    rooms.array.push_back(v);
                }
            }
        }
        why.clear();
        r["note"] = "the builder's own checks (kit materials, exit boxes on floor, budgets) run with rebuild_stage";
        ok = true;
        return r;
    }
    if (command == "rebuild_stage") {
        Package* pkg = package(p, why);
        if (!pkg) return r;
        if (!host_) return why = "the game is not running", r;
        Value results = host_->rebuild_stages(pkg->mod, pkg->manifest, pkg->dir, text(p, "stage"), why);
        if (!why.empty()) return r;
        r["stages"] = results;
        bool all = true;
        for (const auto& v : results.array) all &= v.get("ok").boolean;
        r["ok"] = all;
        r["note"] = "in the stage Link is in, the changed rooms are swapped in where he stands (rooms_swapped), or the stage loads again "
                    "there when its Stage archive changed too; another stage is used from his next way in";
        ok = true;
        return r;
    }
    if (command == "set_stage_switch") {
        // test mode: one of the stage's switches on or off (by its name in the manifest or its number), to try a puzzle's
        // later part (a door that waits for it, a chest that appears on it); the game's log names every switch that changes
        Package* pkg = package(p, why);
        if (!pkg) return r;
        if (!host_) return why = "the game is not running", r;
        if (!host_->test_mode()) return why = "only in test mode (test_mode on): it changes the loaded Quest Log", r;
        std::vector<mod_stages::Stage> stages;
        if (!mod_stages::parse(pkg->manifest, stages, why)) return r;
        const Value& sw = p.get("switch");
        int no = -1;
        if (sw.type == Value::Number && sw.number >= 0 && sw.number <= 127 && std::floor(sw.number) == sw.number) no = int(sw.number);
        for (const auto& s : stages)
            if (sw.type == Value::String && s.switches.count(sw.text) && (text(p, "stage").empty() || s.id == text(p, "stage"))) no = int(s.switches.at(sw.text));
        if (no < 0) return why = "\"switch\" is a switch name of the stage (list_stages shows them) or a number 0..127", r;
        const bool on = p.get("on").type == Value::Bool ? p.get("on").boolean : true;
        if (!host_->set_stage_switch(pkg->mod, unsigned(no), on, why)) return r;
        r["switch"] = double(no);
        r["on"] = on;
        std::string note;
        if (!why.empty()) {  // queued: the game thread was busy, it sets it at its next step
            note = why;
            r["queued"] = true;
            why.clear();
        }
        // the editor's view holds the game still: its actors (a door's bars, a gate, a chest that appears) answer the
        // switch when Play resumes, as the game's own do at their next step (a room reload or a stop with Restore at
        // Stop makes them from the saved switches instead)
        const bool playing = host_->playing();
        r["playing"] = playing;
        if (!playing) note += std::string(note.empty() ? "" : " ") + "The game is held in the editor's view: its doors, gates and chests answer the switch when Play resumes (play).";
        if (!note.empty()) r["note"] = note;
        ok = true;
        return r;
    }
    if (command == "reset_stage_save") {
        Package* pkg = package(p, why);
        if (!pkg) return r;
        if (!host_) return why = "the game is not running", r;
        if (!host_->test_mode()) return why = "only in test mode (test_mode on): it changes the loaded Quest Log", r;
        std::vector<mod_stages::Stage> stages;
        if (!mod_stages::parse(pkg->manifest, stages, why)) return r;
        const std::string only = text(p, "stage");
        Value& groups = r["save_groups"];
        groups.type = Value::Array;
        for (const auto& s : stages) {
            if (!only.empty() && s.id != only) continue;
            if (std::find_if(groups.array.begin(), groups.array.end(), [&](const Value& g) { return g.string() == s.save_group; }) != groups.array.end()) continue;
            if (!host_->reset_stage_save(pkg->mod, s.save_group, why)) return r;
            groups.array.push_back(Value(s.save_group));
        }
        ok = true;
        return r;
    }
    handled = false;
    return r;
}

}  // namespace editor
