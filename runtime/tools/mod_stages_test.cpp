#include "../src/mods/mod_stages_corner.h"
#include "../src/mods/mod_stages_map_floors.h"
#include "../src/mods/mod_stages_map_style.h"
// SPDX-License-Identifier: MPL-2.0
// Mod stages: the manifest's "stages" section, the stage names and the builder's recipe (mod_stages_manifest.h).
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>

#include "mods/mod_stages_scenes.h"
#include "mods/mod_stages_check.h"
#include "mods/mod_stages_lights.h"
#include "mods/mod_stages_manifest.h"

using mods::json::Value;
using namespace mod_stages;

namespace {
Value parse_json(const std::string& s) { return mods::json::parse(s); }

const char* kValid = R"({
  "stages": [{
    "id": "chamber", "template": "Cave01", "kind": "cave", "music_like": "Cave01",
    "entrance": {"stage": "sea", "room": 34, "point": 1},
    "rooms": [
      {"room": 0, "kit": 0, "ground": "assets/room.glb", "material": "rock", "materials": {"wall": "wall_v"},
       "spawns": [{"point": 0, "position": {"x": -1000, "y": 0, "z": 0}, "angle": 90}],
       "exits": [{"id": "to-sea", "box": {"min": {"x": 900, "y": -100, "z": -800}, "max": {"x": 1200, "y": 100, "z": 800}},
                  "to": {"stage": "sea", "room": 34, "point": 1}},
                 {"id": "to-back", "box": {"min": {"x": -900, "y": -100, "z": -800}, "max": {"x": -800, "y": 100, "z": 800}},
                  "to": {"room": 1, "point": 3}}]},
      {"room": 1, "ground": "assets/back.glb",
       "spawns": [{"point": 3, "position": {"x": 0, "y": 0, "z": 0}, "start": "fall"}],
       "exits": [{"id": "to-other", "box": {"min": {"x": 0, "y": 0, "z": 0}, "max": {"x": 1, "y": 1, "z": 1}}, "to": {"stage": "stage:other", "room": 0, "point": 0}}]}
    ],
    "doors": [{"position": {"x": -1000, "y": 0, "z": 0}, "angle": 270, "rooms": [0, 1]}],
    "entries": [{"id": "passage", "stage": "Cave01", "room": 0, "position": {"x": -1300, "y": -200, "z": -900},
                 "size": {"x": 200, "y": 200, "z": 200}, "to": {"room": 0, "point": 0}}]
  }, {
    "id": "other", "template": "Cave01", "entrance": {"stage": "sea", "room": 34, "point": 1},
    "rooms": [{"room": 0, "ground": "assets/other.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}]}]
  }]
})";

// the valid manifest with one change (a JSON text replacement)
bool fails(const std::string& from, const std::string& to, const std::string& reason_part) {
    std::string text = kValid;
    const size_t at = text.find(from);
    assert(at != std::string::npos);
    text.replace(at, from.size(), to);
    std::vector<Stage> out;
    std::string why;
    const bool ok = parse(parse_json(text), out, why);
    if (ok || why.find(reason_part) == std::string::npos) {
        fprintf(stderr, "expected a failure with \"%s\" for %s -> %s, got %s \"%s\"\n", reason_part.c_str(), from.c_str(), to.c_str(), ok ? "success" : "failure",
                why.c_str());
        return false;
    }
    return true;
}
}  // namespace

int main() {
    {
        Stage stage;
        Room room; room.room = 0;
        RoomActor chest; chest.actor = "chest"; chest.flag = 31;
        chest.position.x = 10; chest.position.z = 20;
        room.actors.push_back(chest); stage.rooms.push_back(room);
        Door door; door.a = 0; door.b = 1; door.lock = "boss";
        stage.doors.push_back(door);
        assert(corner_markers(stage, 0, false, 0).empty());
        const auto markers = corner_markers(stage, 0, true, 0);
        assert(markers.size() == 2 && markers[0].kind == 1 && markers[0].x == 10 && markers[0].z == 20);
        assert(corner_markers(stage, 0, true, 1u << 31).size() == 1);
        assert(corner_markers(stage, 1, true, 0).size() == 1);
        assert(corner_markers(stage, 2, true, 0).empty());
    }

    // the dungeon map's floors: which get a button, the game's buttons, floor numbers and labels
    {
        struct R { unsigned room; int floor; };
        const std::vector<R> rooms = {{0, 1}, {1, 1}, {2, 2}, {3, -1}, {4, 3}};
        auto none = [](unsigned) { return false; };
        auto seen = [](unsigned r) { return r == 3; };
        assert((map_floors(rooms, true, none, 0) == std::vector<int>{-1, 1, 2, 3}));
        assert((map_floors(rooms, false, none, 2) == std::vector<int>{2}));
        assert((map_floors(rooms, false, seen, 0) == std::vector<int>{-1, 1}));
        const std::vector<R> many = {{0, -2}, {1, -1}, {2, 1}, {3, 2}, {4, 3}, {5, 4}};
        assert((map_floors(many, true, none, 0) == std::vector<int>{-1, 1, 2, 3, 4}));  // the game's five buttons: the highest five

        // the game's buttons: stacked from the bottom, the lowest floor's at the bottom; a touch finds its button
        for (size_t n = 1; n <= 5; ++n)
            for (size_t i = 0; i < n; ++i) {
                const FloorButton b = floor_button(i);
                assert(floor_button_at(n, b.x + b.w / 2, b.y + b.h / 2) == int(i));
                assert(i == 0 || floor_button(i).y < floor_button(i - 1).y);
            }
        assert(std::fabs(floor_button(0).y + kFloorButtonH / 2 - 345) < 0.01f && std::fabs(floor_button(4).y + kFloorButtonH / 2 - 161) < 0.01f);
        assert(floor_button_at(3, 100, 345) == -1 && floor_button_at(3, 200, 400) == -1 && floor_button_at(0, 200, 345) == -1);
        assert(floor_button_at(2, 200, 253) == -1);  // the third slot: no button of two

        // the game's floor numbers and the buttons' labels
        assert(floor_code(1) == 0x80 && floor_code(2) == 0x81 && floor_code(-1) == 0x7F && floor_code(-3) == 0x7D && floor_code(5) == 0x84);
        for (int f : {-5, -4, -3, -2, -1, 1, 2, 3, 4, 5}) assert(floor_of_code(floor_code(f)) == f);
        assert(floor_of_code(10) == 0 && floor_of_code(0x85) == 0);
        auto english = [](const std::string& n) { return n == "B2" || n == "B1" || n == "1F" || n == "2F" || n == "3F" || n == "4F" ? n : std::string(); };
        auto spanish = [](const std::string& n) {  // (made-up words: what matters is where the number sits)
            return n == "B2" ? std::string("S2") : n == "B1" ? std::string("S1") : n == "1F" ? std::string("P1") : n == "2F" ? std::string("P2") : std::string();
        };
        auto none_text = [](const std::string&) { return std::string(); };
        assert(floor_label(-2, english) == "B2" && floor_label(-3, english) == "B3" && floor_label(5, english) == "5F" && floor_label(4, english) == "4F");
        assert(floor_label(-1, spanish) == "S1" && floor_label(-5, spanish) == "S5" && floor_label(3, spanish) == "P3" && floor_label(5, spanish) == "P5");
        assert(floor_label(-3, none_text) == "B3" && floor_label(2, none_text) == "2F");

        Door boss; boss.a = 2; boss.b = 4; boss.lock = "boss";
        assert(door_on_floor(rooms, boss, 2) && door_on_floor(rooms, boss, 3) && !door_on_floor(rooms, boss, 1));
        Door inner; inner.a = inner.b = 3;
        assert(door_on_floor(rooms, inner, -1) && !door_on_floor(rooms, inner, 1));
    }

    // a room of the dungeon map in the game's style: a hatched dark inside, a light band along the edge, a soft rim
    {
        const uint32_t w = 10, h = 8;
        std::vector<uint8_t> pic(w * h * 4, 0);
        for (uint32_t y = 2; y < 6; ++y)
            for (uint32_t x = 2; x < 8; ++x) pic[(y * w + x) * 4 + 3] = 255;  // a 6 x 4 floor
        uint32_t ow = 0, oh = 0;
        const std::vector<uint8_t> la = room_shape(pic.data(), w, h, 2, ow, oh, 3, 2);
        assert(ow == 26 && oh == 22 && la.size() == size_t(ow) * oh * 2);
        auto at = [&](uint32_t x, uint32_t y) { return std::pair<int, int>{la[(y * ow + x) * 2], la[(y * ow + x) * 2 + 1]}; };
        const uint32_t pad = 3, x0 = pad + 4, y0 = pad + 4;   // the floor's first output pixel
        assert(at(x0, y0 + 3).first > 200 && at(x0, y0 + 3).second == 255);     // the band along the edge: light
        assert(at(x0 + 6, y0 + 4).first < 120 && at(x0 + 6, y0 + 4).second == 255);  // the inside: dark
        assert(at(x0 - 1, y0 + 4).second > 0 && at(x0 - 1, y0 + 4).second < 255);   // the rim just outside
        assert(at(0, 0).second == 0 && at(x0 - 4, y0 + 4).second == 0);               // further out: nothing
        const RoomPicture seen = colour_room(la, ow, oh, kRoomVisited), faint = colour_room(la, ow, oh, kRoomUnvisited);
        auto px = [&](const RoomPicture& p, uint32_t x, uint32_t y) { return &p.rgba[(y * ow + x) * 4]; };
        const uint8_t* inside = px(seen, x0 + 6, y0 + 4);
        assert(inside[0] > 200 && inside[2] < inside[1] && inside[3] == 180);  // sand at the material's alpha
        const uint8_t* edge = px(seen, x0, y0 + 3);
        assert(edge[0] < inside[0] && edge[2] < 40 && edge[3] == 180);         // the brown edge
        assert(px(faint, x0 + 6, y0 + 4)[3] == 100 && px(faint, x0 + 6, y0 + 4)[0] < 120);  // faint grey
        assert(px(seen, 0, 0)[3] == 0);
    }

    std::vector<Stage> stages;
    std::string why;
    assert(parse(parse_json(kValid), stages, why) && why.empty());
    assert(stages.size() == 2);
    const Stage s = stages[0];  // a copy: stages is parsed into again below
    {   // a room's "materials" map takes up to 64 model material names (Nintendo's fullest room has 57 materials)
        auto mapped = [&](unsigned n) {
            std::string m;
            for (unsigned i = 0; i < n; ++i) m += std::string(i ? ", " : "") + "\"part" + std::to_string(i) + "\": \"wall_v\"";
            std::string t = kValid;
            t.replace(t.find("\"materials\": {\"wall\": \"wall_v\"}"), std::strlen("\"materials\": {\"wall\": \"wall_v\"}"), "\"materials\": {" + m + "}");
            std::vector<Stage> out;
            return parse(parse_json(t), out, why) && out[0].rooms[0].materials.size() == n;
        };
        assert(mapped(kMaxMappedMaterials) && kMaxMappedMaterials == 64);
        assert(!mapped(kMaxMappedMaterials + 1) && why.find("materials maps up to 64 model materials") != std::string::npos);
        why.clear();
    }
    assert(s.id == "chamber" && s.template_stage == "Cave01" && s.kind == "cave" && s.music_like == "Cave01");
    assert(s.entrance.stage == "sea" && !s.entrance.own && s.entrance.room == 34 && s.entrance.point == 1);
    assert(s.rooms.size() == 2 && s.rooms[1].kit == 1);  // kit: the room's own number when left out
    assert(s.rooms[0].exits[1].to.own && s.rooms[0].exits[1].to.stage.empty());
    assert(s.rooms[1].exits[0].to.own && s.rooms[1].exits[0].to.stage == "other");
    assert(s.rooms[1].spawns[0].start == "fall");
    assert(s.doors.size() == 1 && s.doors[0].a == 0 && s.doors[0].b == 1);
    assert(s.entries.size() == 1 && s.entries[0].stage == "Cave01");
    assert(inside(s.entries[0], -1300, -200, -900) && inside(s.entries[0], -1250, -100, -850) && !inside(s.entries[0], -1300, -200, -1100) &&
           !inside(s.entries[0], -1300, 50, -900));

    // the section is optional
    assert(parse(parse_json("{}"), stages, why) && stages.empty());

    // what Check refuses
    int bad = 0;
    bad += !fails("\"room\": 1, \"ground\"", "\"room\": 2, \"ground\"", "numbered 0, 1");
    bad += !fails("\"point\": 3, \"position\"", "\"point\": 0, \"position\"", "used twice");
    bad += !fails("\"to\": {\"room\": 1, \"point\": 3}", "\"to\": {\"room\": 1, \"point\": 4}", "spawn its stage does not have");
    bad += !fails("\"stage:other\"", "\"stage:nowhere\"", "does not declare");
    bad += !fails("\"rooms\": [0, 1]", "\"rooms\": [1, 1]", "two different rooms");
    bad += !fails("\"rooms\": [0, 1]", "\"rooms\": [0, 5]", "two different rooms");
    bad += !fails("\"entrance\": {\"stage\": \"sea\", \"room\": 34, \"point\": 1},\n    \"rooms\": [\n      {\"room\": 0",
                  "\"entrance\": {\"stage\": \"stage:other\", \"room\": 0, \"point\": 0},\n    \"rooms\": [\n      {\"room\": 0", "entrance");
    bad += !fails("\"music_like\": \"Cave01\"", "\"music_like\": \"kinBOSS\"", "music_like");
    bad += !fails("\"assets/room.glb\"", "\"../room.glb\"", "ground");
    bad += !fails("\"assets/room.glb\"", "\"assets/room.png\"", "ground");
    bad += !fails("\"kind\": \"cave\"", "\"kind\": \"boss\"", "kind");
    bad += !fails("\"template\": \"Cave01\", \"kind\"", "\"template\": \"Cave0123\", \"kind\"", "template");
    bad += !fails("\"to\": {\"room\": 0, \"point\": 0}}]", "\"to\": {\"room\": 0, \"point\": 7}}]", "entry passage leads to a spawn");
    bad += !fails("\"size\": {\"x\": 200", "\"size\": {\"x\": 2", "size");
    bad += !fails("\"start\": \"fall\"", "\"start\": \"fly\"", "stand, fall or door");
    // a door spawn: names the door, a plain door of its room
    bad += !fails("\"start\": \"fall\"", "\"start\": \"door\"", "names the stage's door");
    bad += !fails("\"start\": \"fall\"", "\"start\": \"fall\", \"door\": 0", "names the stage's door");
    bad += !fails("\"start\": \"fall\"", "\"start\": \"door\", \"door\": 1", "has no door 1");
    bad += !fails("\"id\": \"other\"", "\"id\": \"chamber\"", "duplicate stage id");
    bad += !fails("\"min\": {\"x\": 900", "\"min\": {\"x\": 1300", "min below max");
    bad += !fails("\"music_like\"", "\"musik\"", "unknown stage field");
    assert(!bad);

    // names: "Z" and six letters or digits, the same every time, never one that is taken
    std::set<std::string> taken;
    const std::string a = allocate_name("mod-a", "chamber", [&](const std::string& n) { return taken.count(n) > 0; });
    assert(allocated_name(a) && a == allocate_name("mod-a", "chamber", [](const std::string&) { return false; }));
    assert(a != allocate_name("mod-b", "chamber", [](const std::string&) { return false; }));
    taken.insert(a);
    const std::string b = allocate_name("mod-a", "chamber", [&](const std::string& n) { return taken.count(n) > 0; });
    assert(allocated_name(b) && b != a);
    assert(!allocated_name("Cave01") && !allocated_name("ZABCDEF") && allocated_name("Zab12cd"));
    assert(save_key("mod-a", "chamber") == save_key("mod-a", "chamber") && save_key("mod-a", "chamber") != save_key("mod-a", "other"));

    // the recipe: own places resolved to game names, ground paths to files
    std::map<std::string, std::string> names = {{"chamber", "Zaaaaaa"}, {"other", "Zbbbbbb"}};
    const Value r = recipe(s, "Zaaaaaa", names, [](const std::string& p) { return "/pkg/" + p; });
    assert(r.get("format").number == 1 && r.get("name").string() == "Zaaaaaa" && r.get("template").string() == "Cave01");
    assert(r.get("entrance").get("stage").string() == "sea" && r.get("entrance").get("room").number == 34);
    const auto& rooms = r.get("rooms").array;
    assert(rooms.size() == 2 && rooms[0].get("ground").string() == "/pkg/assets/room.glb" && rooms[1].get("kit").get("room").number == 1 &&
           rooms[1].get("kit").get("stage").string() == "Cave01");
    assert(rooms[0].get("exits").array[0].get("to").get("stage").string() == "sea");
    assert(rooms[0].get("exits").array[1].get("to").get("stage").string() == "Zaaaaaa");
    assert(rooms[1].get("exits").array[0].get("to").get("stage").string() == "Zbbbbbb");
    assert(rooms[0].get("materials").get("wall").string() == "wall_v" && rooms[0].get("material").string() == "rock");
    assert(rooms[0].get("exits").array[0].get("min").array[0].number == 900);
    assert(rooms[1].get("spawns").array[0].get("start").string() == "fall");
    assert(r.get("doors").array.size() == 1 && r.get("doors").array[0].get("rooms").array[1].number == 1);
    assert(r.get("entries").type == Value::Null);  // the entries are the runtime's, not the builder's

    // a door spawn (gap: the game's door arrival, SHUTTER_START): in its door's doorway, facing the room on the
    // door's other side, which he comes into
    {
        auto with = [](const std::string& from, const std::string& to) { std::string t = kValid; const size_t at = t.find(from); assert(at != std::string::npos); t.replace(at, from.size(), to); return t; };
        std::vector<Stage> o;
        std::string w;
        // from room 1 (the door's back) into room 0: he faces the door's way (270, written -90)
        assert(parse(parse_json(with("\"start\": \"fall\"", "\"start\": \"door\", \"door\": 0")), o, w));
        const Spawn& d1 = o[0].rooms[1].spawns[0];
        assert(d1.start == "door" && d1.door == 0 && d1.position.x == -1000 && d1.position.z == 0 && std::fabs(d1.angle - -90) < 1e-9);
        // from room 0 (its front) into room 1: he faces its back (90)
        assert(parse(parse_json(with("\"angle\": 90}],", "\"angle\": 90, \"start\": \"door\", \"door\": 0}],")), o, w));
        assert(std::fabs(o[0].rooms[0].spawns[0].angle - 90) < 1e-9 && o[0].rooms[0].spawns[0].position.x == -1000);
        const Value rr = recipe(o[0], "Zaaaaaa", names, [](const std::string& p) { return "/pkg/" + p; });
        assert(rr.get("rooms").array[0].get("spawns").array[0].get("start").string() == "door" && rr.get("rooms").array[0].get("spawns").array[0].get("position").array[0].number == -1000);
        // a locked door stays shut: refused
        std::string locked = with("\"angle\": 270, \"rooms\": [0, 1]}", "\"angle\": 270, \"rooms\": [0, 1], \"lock\": \"small_key\"}");
        const size_t at = locked.find("\"start\": \"fall\"");
        locked.replace(at, 15, "\"start\": \"door\", \"door\": 0");
        assert(!parse(parse_json(locked), o, w) && w.find("plain door") != std::string::npos);
    }

    // phase 2: kits from any stage, a kit room as it is, actors, locked doors, joins, warps, save groups
    {
        const char* dungeon = R"({"stages": [{
          "id": "keep", "template": "Cave01", "kind": "dungeon", "save_group": "keep",
          "entrance": {"stage": "sea", "room": 34, "point": 1},
          "rooms": [
            {"room": 0, "ground": "kit", "kit": {"stage": "M_NewD2", "room": 3},
             "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}],
             "actors": [{"id": "key", "actor": "chest", "item": "small_key", "position": {"x": 1, "y": 0, "z": 2}, "angle": 90},
                        {"id": "boko", "actor": "bokoblin", "variant": "shield", "position": {"x": 3, "y": 0, "z": 0}},
                        {"id": "pot", "actor": "pot", "position": {"x": 5, "y": 0, "z": 0}},
                        {"id": "lava", "actor": "lava", "position": {"x": 0, "y": -50, "z": 400}, "size": {"x": 2000, "z": 1240}, "angle": 90},
                        {"id": "heat", "actor": "heat_shimmer", "position": {"x": 0, "y": 0, "z": 0}}]},
            {"room": 1, "ground": "assets/b.glb", "spawns": [{"point": 1, "position": {"x": 0, "y": 0, "z": 0}}],
             "actors": [{"id": "big", "actor": "chest", "item": "boss_key", "position": {"x": 0, "y": 0, "z": 0}}]},
            {"room": 2, "ground": "assets/c.glb", "spawns": [{"point": 2, "position": {"x": 0, "y": 0, "z": 0}}]},
            {"room": 3, "ground": "assets/d.glb", "spawns": [{"point": 3, "position": {"x": 0, "y": 0, "z": 0}}]}
          ],
          "doors": [{"position": {"x": 0, "y": 0, "z": 0}, "rooms": [0, 1], "lock": "small_key"},
                    {"position": {"x": 0, "y": 0, "z": 0}, "rooms": [1, 2], "lock": "boss"},
                    {"position": {"x": 0, "y": 0, "z": 0}, "rooms": [0, 2], "lock": "shutter", "switch": 5}],
          "joins": [[2, 3]],
          "warps": [{"id": "home", "room": 3, "position": {"x": 0, "y": 0, "z": 0}, "size": {"x": 100, "y": 100, "z": 100}}]
        }]})";
        std::vector<Stage> d;
        assert(parse(parse_json(dungeon), d, why) && why.empty());
        const Stage& k = d[0];
        assert(k.keys && k.rooms[0].kit_ground && k.rooms[0].kit_stage == "M_NewD2" && k.rooms[0].kit == 3);
        assert(k.rooms[0].actors[0].flag == 0 && k.rooms[1].actors[0].flag == 1);  // chests numbered in order
        assert(k.doors[0].switch_no == 0x7F && k.doors[1].switch_no == 0x7E && k.doors[2].switch_no == 5);
        assert(k.warps[0].to == k.entrance && k.joins.size() == 1);
        const Value kr = recipe(k, "Zkkkkkk", {{"keep", "Zkkkkkk"}}, [](const std::string& p) { return p; });
        assert(kr.get("keys").boolean);
        const auto& r0 = kr.get("rooms").array[0];
        assert(r0.get("kit_ground").boolean && r0.get("ground").string().empty() && r0.get("kit").get("stage").string() == "M_NewD2");
        const auto& acts = r0.get("actors").array;
        assert(acts.size() == 5 && acts[0].get("tag").string() == "TRES" && acts[0].get("name").string() == "takara2");
        // the game's lava floor (magma: room path 0 of its own for the glow, its size in scale steps of 100 units) and
        // Dragon Roost's heat haze
        assert(acts[3].get("tag").string() == "SCOB" && acts[3].get("name").string() == "magma" && uint32_t(acts[3].get("params").number) == 0u);
        {
            const auto& path = acts[3].get("path").array;  // a grid over the floor round its position, the first point copied last
            assert(path.size() >= 3 && path.size() <= 60 && path.front().array[3].number == 1);
            for (size_t i = 0; i < 3; ++i) assert(path.front().array[i].number == path.back().array[i].number);
            for (const auto& q : path)
                assert(std::fabs(q.array[0].number) <= 1000 && std::fabs(q.array[2].number - 400) <= 620 && q.array[1].number == -50);
            assert(4 * path.size() < 256);  // the game's dome count is a byte
        }
        assert(acts[3].get("scale").array.size() == 3 && acts[3].get("scale").array[0].number == 20 && acts[3].get("scale").array[1].number == 10 &&
               acts[3].get("scale").array[2].number == 12 && acts[3].get("angle").number == 90 && acts[3].get("position").array[1].number == -50);
        assert(acts[4].get("tag").string() == "ACTR" && acts[4].get("name").string() == "YkgrON" && uint32_t(acts[4].get("params").number) == 0x0010FF00u &&
               acts[4].get("scale").type == Value::Null);
        {NativeActor n;std::string w2;assert(!native_actor("lava", "", "", 0, n, w2) && w2.find("size") != std::string::npos);
         assert(native_actor("lava", "", "", 0, n, w2, 99999, 50) && n.scale[0] == 255 && n.scale[2] == 1);}
        assert(uint32_t(acts[0].get("params").number) == 0xFF000000u && uint32_t(acts[0].get("angle_z").number) == 0x15FF);
        assert(acts[1].get("tag").string() == "ACTR" && acts[1].get("name").string() == "Bk" && uint32_t(acts[1].get("params").number) == 0xFFFFFF24u);
        assert(acts[2].get("name").string() == "kotubo" && uint32_t(acts[2].get("params").number) == 0x707FFF3Fu);  // without "drops": empty, as ever
        const auto& big = kr.get("rooms").array[1].get("actors").array[0];
        assert(big.get("name").string() == "takara4" && uint32_t(big.get("params").number) == (0xFF000000u | 3u << 20 | 1u << 7) && uint32_t(big.get("angle_z").number) == 0x4EFF);
        const auto& doors = kr.get("doors").array;
        assert(uint32_t(doors[0].get("params").number) == 0x0FFFF47Fu && doors[0].get("name").string() == "door10");
        assert(uint32_t(doors[1].get("params").number) == 0x0FFFF17Eu && doors[1].get("name").string() == "door20");
        assert(uint32_t(doors[2].get("params").number) == 0x0FFFF005u);
        assert(kr.get("joins").array.size() == 1);
        assert(inside(k.warps[0], 0, 50, 0) && !inside(k.warps[0], 0, 150, 0));

        auto refuse = [&](const std::string& from, const std::string& to, const std::string& part) {
            std::string text = dungeon;
            const size_t at = text.find(from);
            assert(at != std::string::npos);
            text.replace(at, from.size(), to);
            std::vector<Stage> out;
            std::string w;
            const bool ok = parse(parse_json(text), out, w);
            if (ok || w.find(part) == std::string::npos) {
                fprintf(stderr, "expected \"%s\" for %s -> %s, got %s \"%s\"\n", part.c_str(), from.c_str(), to.c_str(), ok ? "success" : "failure", w.c_str());
                return false;
            }
            return true;
        };
        int bad2 = 0;
        bad2 += !refuse("\"item\": \"small_key\"", "\"item\": \"map\"", "small-key door needs a small key");
        bad2 += !refuse("\"item\": \"boss_key\"", "\"item\": \"compass\"", "boss door needs a boss key");
        bad2 += !refuse("\"actor\": \"bokoblin\", \"variant\": \"shield\"", "\"actor\": \"bokoblin\", \"variant\": \"axe\"", "unknown variant");
        bad2 += !refuse("\"actor\": \"pot\"", "\"actor\": \"dragon\"", "not an actor a stage's room can hold");
        bad2 += !refuse("\"lock\": \"shutter\", \"switch\": 5", "\"lock\": \"shutter\"", "shutter opens on a switch");
        bad2 += !refuse("\"lock\": \"shutter\", \"switch\": 5", "\"lock\": \"shutter\", \"switch\": 100", "shutter opens on a switch");
        bad2 += !refuse("\"lock\": \"boss\"}", "\"lock\": \"golden\"}", "lock is none");
        bad2 += !refuse("\"joins\": [[2, 3]]", "\"joins\": []", "room 3 can't be reached");
        bad2 += !refuse(", \"size\": {\"x\": 2000, \"z\": 1240}", "", "lava needs its size");
        bad2 += !refuse("\"size\": {\"x\": 2000, \"z\": 1240}", "\"size\": {\"x\": 50, \"z\": 1240}", "lava's size is");
        bad2 += !refuse("\"actor\": \"heat_shimmer\", \"position\"", "\"actor\": \"heat_shimmer\", \"size\": {\"x\": 500, \"z\": 500}, \"position\"", "only lava has a size");
        {  // while editing (the editor's validation) a room nothing leads to yet is kept; the game's parse refuses it
            std::string text = dungeon;
            text.replace(text.find("\"joins\": [[2, 3]]"), std::strlen("\"joins\": [[2, 3]]"), "\"joins\": []");
            std::vector<Stage> out;
            std::string w;
            assert(parse(parse_json(text), out, w, false) && out[0].rooms.size() == 4);
            assert(!parse(parse_json(text), out, w));
        }
        bad2 += !refuse("\"joins\": [[2, 3]]", "\"joins\": [[2, 2]]", "two different rooms");
        bad2 += !refuse("\"kit\": {\"stage\": \"M_NewD2\", \"room\": 3}", "\"kit\": {\"stage\": \"M_NewD2\"}", "kit is a room");
        bad2 += !refuse("\"id\": \"pot\", \"actor\": \"pot\"", "\"id\": \"pot\", \"actor\": \"pot\", \"item\": \"map\"", "only a chest holds an item");
        bad2 += !refuse("\"id\": \"pot\"", "\"id\": \"key\"", "duplicate actor id");
        assert(!bad2);
    }

    // the stage's light from another stage ("light"): parsed, into the recipe, and refused when malformed
    {
        std::string text = kValid;
        text.replace(text.find("\"music_like\": \"Cave01\","), 0, "\"light\": {\"stage\": \"sea\", \"room\": 44}, ");
        std::vector<Stage> m;
        assert(parse(parse_json(text), m, why) && m[0].light_stage == "sea" && m[0].light_room == 44);
        const Value lr = recipe(m[0], "Zaaaaaa", {{"chamber", "Zaaaaaa"}, {"other", "Zbbbbbb"}}, [](const std::string& p) { return p; });
        assert(lr.get("light").get("stage").string() == "sea" && lr.get("light").get("room").number == 44);
        assert(recipe(s, "Zaaaaaa", names, [](const std::string& p) { return p; }).get("light").type == Value::Null);  // the template's light
        for (const char* bad : {"\"light\": {\"stage\": \"sea\", \"room\": 64}, ", "\"light\": {\"stage\": \"\"}, ", "\"light\": \"sea\", ",
                                "\"light\": {\"stage\": \"sea\", \"hour\": 12}, "}) {
            std::string t = kValid;
            t.replace(t.find("\"music_like\": \"Cave01\","), 0, bad);
            assert(!parse(parse_json(t), m, why) && why.find("light") != std::string::npos);
        }
    }

    // per-room light: named lights ("lights") a room names, a room's own light, the stage light's colour fields
    {
        const std::string lights =
            "\"lights\": {\"warm\": {\"ambient\": \"#402010\", \"light_colour\": \"#ffc080\", \"fog_colour\": \"#301808\", \"fog_near\": 0, \"fog_far\": 40}, "
            "\"dark\": {\"stage\": \"M_NewD2\", \"room\": 4}}, ";
        std::string text = kValid;
        text.replace(text.find("\"music_like\": \"Cave01\","), 0, lights);
        text.replace(text.find("\"spawns\""), 0, "\"light\": \"warm\", ");
        std::vector<Stage> m;
        assert(parse(parse_json(text), m, why));
        assert(m[0].lights.size() == 2 && m[0].lights["warm"].colours["ambient"] == "#402010" && *m[0].lights["warm"].fog_far == 40);
        assert(m[0].lights["dark"].stage == "M_NewD2" && m[0].lights["dark"].room == 4 && !m[0].lights["dark"].fields());
        assert(m[0].rooms[0].light_name == "warm" && m[0].rooms[0].light.empty());
        Value lr = recipe(m[0], "Zaaaaaa", {{"chamber", "Zaaaaaa"}, {"other", "Zbbbbbb"}}, [](const std::string& p) { return p; });
        assert(lr.get("light").type == Value::Null);  // no stage light
        assert(lr.get("lights").get("warm").get("light_colour").string() == "#ffc080" && lr.get("lights").get("warm").get("fog_far").number == 40);
        assert(lr.get("lights").get("dark").get("stage").string() == "M_NewD2" && lr.get("lights").get("dark").get("room").number == 4);
        assert(lr.get("rooms").array[0].get("light").string() == "warm");
        {   // "surfaces": the game's collision attributes per material (mod_stages_surfaces.h), into the recipe; refusals
            std::string sf = kValid;
            sf.replace(sf.find("\"spawns\""), 0, "\"surfaces\": {\"roof\": {\"wall\": \"no_grab\", \"pass\": [\"camera\", \"arrows\"]}, "
                                                  "\"pit\": {\"ground\": \"abyss\", \"special\": 3, \"sound\": 7, \"shadows\": false, \"wall\": 9}}, ");
            assert(parse(parse_json(sf), m, why));
            const auto& ss = m[0].rooms[0].surfaces;
            assert(ss.size() == 2 && ss.at("roof").wall == 2u && !ss.at("roof").ground && ss.at("roof").pass == (std::vector<std::string>{"camera", "arrows"}));
            assert(ss.at("pit").ground == 4u && ss.at("pit").special == 3u && ss.at("pit").sound == 7u && !ss.at("pit").shadows && ss.at("pit").wall == 9u);
            const Value sr = recipe(m[0], "Zaaaaaa", {{"chamber", "Zaaaaaa"}, {"other", "Zbbbbbb"}}, [](const std::string& p) { return p; });
            const Value& rs = sr.get("rooms").array[0].get("surfaces");
            assert(rs.get("roof").get("wall").string() == "no_grab" && rs.get("roof").get("pass").array.size() == 2);
            assert(rs.get("pit").get("ground").string() == "abyss" && rs.get("pit").get("wall").number == 9 && rs.get("pit").get("shadows").type == Value::Bool &&
                   !rs.get("pit").get("shadows").boolean && rs.get("pit").get("sound").number == 7);
            for (const char* wrong : {"{\"roof\": {}}", "{\"roof\": {\"wall\": \"sticky\"}}", "{\"roof\": {\"wall\": 16}}", "{\"roof\": {\"ground\": 32}}",
                                      "{\"roof\": {\"special\": \"no_grab\"}}", "{\"roof\": {\"pass\": [\"hookshot\"]}}", "{\"roof\": {\"pass\": [\"camera\", \"camera\"]}}",
                                      "{\"roof\": {\"shadows\": 0}}", "{\"roof\": {\"colour\": 1}}", "{\"roof\": {\"wall\": 1.5}}", "[]"}) {
                std::string t = kValid;
                t.replace(t.find("\"spawns\""), 0, std::string("\"surfaces\": ") + wrong + ", ");
                assert(!parse(parse_json(t), m, why) && why.find("surfaces") != std::string::npos);
            }
        }
        {   // "point_lights": coloured lights of the room, parsed with their defaults; refusals
            std::string pl = kValid;
            pl.replace(pl.find("\"spawns\""), 0, "\"point_lights\": [{\"id\": \"lantern\", \"position\": {\"x\": 100, \"y\": 200, \"z\": -50}, \"colour\": \"#ff8020\", "
                                                  "\"intensity\": 1.5, \"radius_m\": 8, \"flicker\": 0.6, \"night_only\": true}, {\"id\": \"plain\", \"position\": {\"x\": 0, \"y\": 0, \"z\": 0}}], ");
            assert(parse(parse_json(pl), m, why));
            const auto& ls = m[0].rooms[0].point_lights;
            assert(ls.size() == 2 && ls[0].colour == (std::array<uint8_t, 3>{255, 0x80, 0x20}) && ls[0].intensity == 1.5 && ls[0].radius_m == 8 && ls[0].flicker == .6 &&
                   ls[0].night_only && ls[0].position.y == 200 && ls[1].radius_m == 6 && !ls[1].night_only && ls[1].colour[0] == 255);
            const Room::PointLight lantern = ls[0];  // (later parses replace the stage)
            for (const char* wrong : {"[{\"id\": \"a\"}]", "[{\"id\": \"a\", \"position\": {\"x\": 0, \"y\": 0, \"z\": 0}, \"colour\": \"red\"}]",
                                      "[{\"id\": \"a\", \"position\": {\"x\": 0, \"y\": 0, \"z\": 0}, \"radius_m\": 60}]",
                                      "[{\"id\": \"a\", \"position\": {\"x\": 0, \"y\": 0, \"z\": 0}, \"intensity\": 0}]",
                                      "[{\"id\": \"a\", \"position\": {\"x\": 0, \"y\": 0, \"z\": 0}, \"night_only\": 1}]",
                                      "[{\"id\": \"a\", \"position\": {\"x\": 0, \"y\": 0, \"z\": 0}, \"glow\": 1}]",
                                      "[{\"id\": \"a\", \"position\": {\"x\": 0, \"y\": 0, \"z\": 0}}, {\"id\": \"a\", \"position\": {\"x\": 0, \"y\": 0, \"z\": 0}}]"}) {
                std::string t = kValid;
                t.replace(t.find("\"spawns\""), 0, std::string("\"point_lights\": ") + wrong + ", ");
                assert(!parse(parse_json(t), m, why) && why.find("point") != std::string::npos);
            }
            // the light's record: the HD game's 0x30 bytes, 1.0 at +0x20 (its dKy_setLight reads it; every game light has it),
            // the game's table index at +0x1C left alone; off: no colour, no power
            static_assert(lights::kBytes == 0x30 && lights::kHdField == 0x20);
            std::array<uint8_t, lights::kBytes> rec;
            rec.fill(0xAB);
            lights::write(rec.data(), lantern, true);
            auto be32 = [&](size_t at) { return uint32_t(rec[at]) << 24 | uint32_t(rec[at + 1]) << 16 | uint32_t(rec[at + 2]) << 8 | rec[at + 3]; };
            auto bef = [&](size_t at) { const uint32_t v = be32(at); float f; std::memcpy(&f, &v, 4); return f; };
            assert(bef(0x00) == 100 && bef(0x04) == 200 && bef(0x08) == -50);
            assert((rec[0x0C] << 8 | rec[0x0D]) == 900 && (rec[0x0E] << 8 | rec[0x0F]) == 452 && (rec[0x10] << 8 | rec[0x11]) == 113);  // #ff8020 x 1.5 x 600/255
            assert(bef(0x14) == 800 && std::fabs(bef(0x18) - 150) < 1e-3 && bef(lights::kHdField) == 1.0f && be32(lights::kIndex) == 0xABABABABu);
            lights::write(rec.data(), lantern, false);
            assert(rec[0x0C] == 0 && rec[0x0D] == 0 && bef(0x14) == 0 && bef(0x18) == 0 && bef(lights::kHdField) == 1.0f && be32(lights::kIndex) == 0xABABABABu);
            std::string many = "[";
            for (unsigned i = 0; i <= kMaxPointLights; ++i) many += std::string(i ? ", " : "") + "{\"id\": \"l" + std::to_string(i) + "\", \"position\": {\"x\": 0, \"y\": 0, \"z\": 0}}";
            std::string t = kValid;
            t.replace(t.find("\"spawns\""), 0, "\"point_lights\": " + many + "], ");
            assert(!parse(parse_json(t), m, why) && why.find("up to 16") != std::string::npos);
        }
        // a room's own light, inline
        std::string own = kValid;
        own.replace(own.find("\"spawns\""), 0, "\"light\": {\"fog_colour\": \"#0a1830\", \"water_colour\": \"#123c8c\", \"fog_far\": 25}, ");
        assert(parse(parse_json(own), m, why) && m[0].rooms[0].light.colours["fog_colour"] == "#0a1830" && light_value(m[0].rooms[0].light).get("water_colour").string() == "#123c8c" && m[0].rooms[0].light_name.empty());
        lr = recipe(m[0], "Zaaaaaa", {{"chamber", "Zaaaaaa"}, {"other", "Zbbbbbb"}}, [](const std::string& p) { return p; });
        assert(lr.get("rooms").array[0].get("light").get("fog_far").number == 25 && lr.get("lights").type == Value::Null);
        // a room's light vector (LGTV): where its light comes from, its power, the two HD floats, a tint and a flicker
        {
            std::string vec = kValid;
            vec.replace(vec.find("\"spawns\""), 0, "\"light\": {\"light_from\": {\"x\": -6000, \"y\": 300, \"z\": 0}, \"light_power\": 3, \"light_hd\": [2, 0.5], "
                                                    "\"light_tint\": \"#ff3000\", \"light_flicker\": 200}, ");
            assert(parse(parse_json(vec), m, why) && m[0].rooms[0].light.vector() && !m[0].rooms[0].light.fields() && (*m[0].rooms[0].light.from)[0] == -6000);
            const Value lv = recipe(m[0], "Zaaaaaa", {{"chamber", "Zaaaaaa"}, {"other", "Zbbbbbb"}}, [](const std::string& p) { return p; }).get("rooms").array[0].get("light");
            assert(lv.get("light_from").get("y").number == 300 && lv.get("light_power").number == 3 && lv.get("light_hd").array[1].number == .5 &&
                   lv.get("light_tint").string() == "#ff3000" && lv.get("light_flicker").number == 200);
            for (const char* wrong : {"\"light_power\": 11", "\"light_power\": -1", "\"light_from\": {\"x\": 1}", "\"light_hd\": [1]", "\"light_hd\": [1, 11]",
                                      "\"light_tint\": \"red\"", "\"light_flicker\": 256", "\"light_flicker\": 1.5"}) {
                std::string t = kValid;
                t.replace(t.find("\"spawns\""), 0, std::string("\"light\": {") + wrong + "}, ");
                assert(!parse(parse_json(t), m, why) && why.find("light_") != std::string::npos);
            }
            std::string sv = kValid;  // a stage light of only light_* fields
            sv.replace(sv.find("\"music_like\": \"Cave01\","), 0, "\"light\": {\"light_power\": 0.5}, ");
            assert(parse(parse_json(sv), m, why) && recipe(m[0], "Zaaaaaa", {{"chamber", "Zaaaaaa"}, {"other", "Zbbbbbb"}}, [](const std::string& p) { return p; })
                                                            .get("light").get("light_power").number == .5);
        }
        // the stage light's colour fields, with or without a stage
        std::string st = kValid;
        st.replace(st.find("\"music_like\": \"Cave01\","), 0, "\"light\": {\"ambient\": \"#101010\"}, ");
        assert(parse(parse_json(st), m, why) && m[0].light_stage.empty() && m[0].light_fields.colours.size() == 1);
        lr = recipe(m[0], "Zaaaaaa", {{"chamber", "Zaaaaaa"}, {"other", "Zbbbbbb"}}, [](const std::string& p) { return p; });
        assert(lr.get("light").get("ambient").string() == "#101010" && lr.get("light").get("stage").type == Value::Null);
        // without any light the recipe has none (the output is the old one)
        assert(recipe(s, "Zaaaaaa", names, [](const std::string& p) { return p; }).get("lights").type == Value::Null);
        const std::pair<const char*, const char*> bad[] = {
            {"\"light\": \"warm\", ", "\"light\": \"cold\", "},  // an unknown name
            {"\"fog_far\": 40", "\"fog_far\": 0"},              // out of range
            {"\"fog_near\": 0", "\"fog_near\": 50"},            // near beyond far
            {"#402010", "#40201"},                              // not a colour
            {"#402010", "red"},
            {"\"fog_near\": 0", "\"fog_start\": 0"},            // an unknown field
            {"\"dark\": {", "\"Dark\": {"},                     // not a name
            {"\"room\": 4}", "\"room\": 64}"},
        };
        for (const auto& [from, to] : bad) {
            std::string t = text;
            t.replace(t.find(from), std::strlen(from), to);
            assert(!parse(parse_json(t), m, why) && why.find("light") != std::string::npos);
        }
        std::string room_only = kValid;  // a stage light's room needs its stage
        room_only.replace(room_only.find("\"music_like\": \"Cave01\","), 0, "\"light\": {\"room\": 3}, ");
        assert(!parse(parse_json(room_only), m, why));
        std::string many = kValid;  // more than 4 borrowed stages
        many.replace(many.find("\"music_like\": \"Cave01\","), 0,
                     "\"light\": {\"stage\": \"sea\"}, \"lights\": {\"a\": {\"stage\": \"M_NewD2\"}, \"b\": {\"stage\": \"kindan\"}, \"c\": {\"stage\": \"Siren\"}, "
                     "\"d\": {\"stage\": \"M_Dai\"}}, ");
        assert(!parse(parse_json(many), m, why) && why.find("stages") != std::string::npos);
    }

    // the game's trees: variants, a large tree's size (into the scaled-actor table), refusals
    {
        mod_stages::NativeActor n;
        std::string w;
        assert(mod_stages::native_actor("tree", "", "", 0, n, w) && n.name == "swood" && n.params == 0x10 && !n.scalable);
        assert(mod_stages::native_actor("tree", "small_3", "", 0, n, w) && n.params == 0x13);
        assert(mod_stages::native_actor("tree", "large", "", 0, n, w) && n.name == "lwood" && n.scalable);
        assert(mod_stages::native_actor("tree", "palm", "", 0, n, w) && n.name == "Oyashi");
        assert(!mod_stages::native_actor("tree", "oak", "", 0, n, w) && w.find("small_3") != std::string::npos);
        std::string text = kValid;
        const std::string tree = "{\"id\": \"t1\", \"actor\": \"tree\", \"variant\": \"large\", \"scale\": 1.3, \"position\": {\"x\": 0, \"y\": 0, \"z\": 0}}";
        text.replace(text.find("\"spawns\""), 0, "\"actors\": [" + tree + "], ");
        std::vector<Stage> m;
        assert(parse(parse_json(text), m, why) && m[0].rooms[0].actors.size() == 1 && m[0].rooms[0].actors[0].scale == 1.3);
        const Value tr = recipe(m[0], "Zaaaaaa", {{"chamber", "Zaaaaaa"}, {"other", "Zbbbbbb"}}, [](const std::string& p) { return p; });
        const Value& e = tr.get("rooms").array[0].get("actors").array[0];
        assert(e.get("tag").string() == "SCOB" && e.get("name").string() == "lwood" && e.get("scale").number == 1.3);
        for (const char* bad : {"\"scale\": 1.3", "\"scale\": 2"}) {
            std::string t = text;
            if (std::string(bad) == "\"scale\": 1.3") t.replace(t.find("\"large\""), 7, "\"small\"");  // a small tree has no size
            else t.replace(t.find("\"scale\": 1.3"), 12, bad);
            assert(!parse(parse_json(t), m, why) && why.find("scale") != std::string::npos);
        }
    }

    // a room's own picture on the dungeon map ("map_image")
    {
        std::string text = kValid;
        text.replace(text.find("\"materials\": {\"wall\": \"wall_v\"}"), 0, "\"map_image\": \"map/chamber.png\", ");
        std::vector<Stage> m;
        assert(parse(parse_json(text), m, why) && m[0].rooms[0].map_image == "map/chamber.png" && m[0].rooms[1].map_image.empty());
        for (const char* bad : {"\"map/chamber.jpg\"", "\"../chamber.png\"", "\"/abs/chamber.png\"", "7"}) {
            std::string t = text;
            t.replace(t.find("\"map/chamber.png\""), std::strlen("\"map/chamber.png\""), bad);
            assert(!parse(parse_json(t), m, why) && why.find("map_image") != std::string::npos);
        }
    }

    // texture overrides: a kit texture's picture replaced by a package PNG, in this room's kit copy only
    {
        std::string text = kValid;
        text.replace(text.find("\"materials\": {\"wall\": \"wall_v\"}"), 0, "\"textures\": {\"Txy_koori8\": \"assets/ice.png\", \"Txq_toudo.\": \"assets/brass.png\"}, ");
        std::vector<Stage> m;
        assert(parse(parse_json(text), m, why) && m[0].rooms[0].textures.size() == 2 && m[0].rooms[0].textures.at("Txy_koori8") == "assets/ice.png" &&
               m[0].rooms[1].textures.empty());
        const Value tr = recipe(m[0], "Zaaaaaa", {{"chamber", "Zaaaaaa"}, {"other", "Zbbbbbb"}}, [](const std::string& p) { return "/pkg/" + p; });
        assert(tr.get("rooms").array[0].get("textures").get("Txy_koori8").string() == "/pkg/assets/ice.png");
        assert(tr.get("rooms").array[1].get("textures").type == Value::Null);
        for (const char* bad : {"\"assets/ice.jpg\"", "\"../ice.png\"", "\"/abs/ice.png\"", "7"}) {
            std::string t = text;
            t.replace(t.find("\"assets/ice.png\""), std::strlen("\"assets/ice.png\""), bad);
            assert(!parse(parse_json(t), m, why) && why.find("textures") != std::string::npos);
        }
        std::string t = text;
        t.replace(t.find("\"Txy_koori8\""), std::strlen("\"Txy_koori8\""), "\"Txy koori\"");
        assert(!parse(parse_json(t), m, why) && why.find("textures") != std::string::npos);
        // check: a missing picture, and a picture of a size the builder refuses (100 x 64), are errors
        auto png = [](uint32_t w, uint32_t h) {
            std::vector<uint8_t> b = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R'};
            for (uint32_t v : {w, h})
                for (int k = 3; k >= 0; --k) b.push_back(uint8_t(v >> (8 * k)));
            b.insert(b.end(), {8, 6, 0, 0, 0, 0, 0, 0, 0});
            return b;
        };
        for (const auto& [ice, expect] : std::vector<std::pair<std::vector<uint8_t>, std::string>>{{{}, "missing"}, {png(100, 64), "100 x 64"}, {png(512, 1024), ""}}) {
            const auto probs = check(parse_json(text), [&](const std::string& p) { return p == "assets/ice.png" ? ice : p == "assets/brass.png" ? png(256, 256) : std::vector<uint8_t>{}; });
            bool found = false;
            for (const auto& pr : probs) found |= pr.field == "rooms/0/textures/Txy_koori8" && pr.severity == "error" && pr.message.find(expect) != std::string::npos;
            assert(found == !expect.empty());
        }
    }

    // extra materials: new materials of the room, copies of a kit material sampling package PNGs
    {
        std::string text = kValid;
        text.replace(text.find("\"materials\": {\"wall\": \"wall_v\"}"), 0,
                     "\"extra_materials\": {\"wall_lower\": {\"from\": \"wall_v\", \"textures\": {\"Txy_koori6\": \"stage-tex/lower.png\"}}, "
                     "\"pillar\": {\"from\": \"wall_v\", \"textures\": {\"Txy_koori6\": \"stage-tex/lower.png\", \"Txq_toudo.\": \"stage-tex/brass.png\"}}}, ");
        std::vector<Stage> m;
        assert(parse(parse_json(text), m, why));
        const auto& xs = m[0].rooms[0].extra_materials;
        assert(xs.size() == 2 && xs.at("wall_lower").from == "wall_v" && xs.at("wall_lower").textures.at("Txy_koori6") == "stage-tex/lower.png" &&
               xs.at("pillar").textures.size() == 2 && m[0].rooms[1].extra_materials.empty());
        const Value tr = recipe(m[0], "Zaaaaaa", {{"chamber", "Zaaaaaa"}, {"other", "Zbbbbbb"}}, [](const std::string& p) { return "/pkg/" + p; });
        const Value& rx = tr.get("rooms").array[0].get("extra_materials");
        assert(rx.get("pillar").get("from").string() == "wall_v" && rx.get("pillar").get("textures").get("Txq_toudo.").string() == "/pkg/stage-tex/brass.png");
        assert(tr.get("rooms").array[1].get("extra_materials").type == Value::Null);
        // packed pictures: all the room's or some of them; the recipe names the files; no setting, no field in it
        assert(tr.get("rooms").array[0].get("packed_textures").type == Value::Null);
        auto packed = [&](const std::string& value) {
            std::string t = text;
            t.replace(t.find("\"extra_materials\""), 0, "\"packed_textures\": " + value + ", ");
            return parse_json(t);
        };
        auto packed_recipe = [&] { return recipe(m[0], "Zaaaaaa", {{"chamber", "Zaaaaaa"}, {"other", "Zbbbbbb"}}, [](const std::string& p) { return "/pkg/" + p; }).get("rooms").array[0].get("packed_textures"); };
        assert(parse(packed("true"), m, why) && m[0].rooms[0].packs("stage-tex/lower.png") && m[0].rooms[0].packs("stage-tex/brass.png") && !m[0].rooms[1].pack_all);
        assert(packed_recipe().get("pictures").boolean && packed_recipe().get("version").number == picture_packer::kVersion);
        assert(parse(packed("[\"stage-tex/brass.png\"]"), m, why) && !m[0].rooms[0].packs("stage-tex/lower.png") && m[0].rooms[0].packs("stage-tex/brass.png"));
        assert(packed_recipe().get("pictures").array.size() == 1 && packed_recipe().get("pictures").array[0].string() == "/pkg/stage-tex/brass.png");
        assert(parse(packed("false"), m, why) && packed_recipe().type == Value::Null);
        for (const char* wrong : {"1", "[]", "\"stage-tex/brass.png\"", "[\"stage-tex/other.png\"]", "[\"stage-tex/brass.png\", \"stage-tex/brass.png\"]", "{}"})
            assert(!parse(packed(wrong), m, why) && why.find("packed_textures") != std::string::npos);
        // the shape: a name of letters, digits, _ . -; "from" and 1..4 textures; pictures of the package; nothing else
        const std::vector<std::pair<std::string, std::string>> bad = {
            {"\"wall_lower\"", "\"wall lower\""},
            {"\"from\": \"wall_v\", \"textures\": {\"Txy_koori6\": \"stage-tex/lower.png\"}}, ", "\"from\": \"wall_v\", \"textures\": {}}, "},
            {"\"from\": \"wall_v\", \"textures\": {\"Txy_koori6\": \"stage-tex/lower.png\"}}, ", "\"from\": \"\", \"textures\": {\"Txy_koori6\": \"stage-tex/lower.png\"}}, "},
            {"\"from\": \"wall_v\", \"textures\": {\"Txy_koori6\": \"stage-tex/lower.png\"}}, ", "\"from\": \"wall_v\", \"shader\": 1, \"textures\": {\"Txy_koori6\": \"stage-tex/lower.png\"}}, "},
            {"\"Txy_koori6\": \"stage-tex/lower.png\"}}, ", "\"Txy_koori6\": \"../lower.png\"}}, "},
            {"\"Txy_koori6\": \"stage-tex/lower.png\"}}, ", "\"Txy_koori6\": \"stage-tex/lower.jpg\"}}, "},
            {"\"Txy_koori6\": \"stage-tex/lower.png\"}}, ", "\"Txy_koori6\": \"stage-tex/lower.png\", \"a\": \"x/a.png\", \"b\": \"x/b.png\", \"c\": \"x/c.png\", \"d\": \"x/d.png\"}}, "}};
        for (const auto& [from, to] : bad) {
            std::string t = text;
            t.replace(t.find(from), from.size(), to);
            assert(!parse(parse_json(t), m, why) && why.find("extra") != std::string::npos);
        }
        // up to 64 extra materials and 64 different pictures a room (each texture here a picture of its own)
        auto many = [&](unsigned materials, unsigned each) {
            std::string x = "\"extra_materials\": {";
            for (unsigned k = 0; k < materials; ++k) {
                x += std::string(k ? ", " : "") + "\"m" + std::to_string(k) + "\": {\"from\": \"wall_v\", \"textures\": {";
                for (unsigned j = 0; j < each; ++j) x += std::string(j ? ", " : "") + "\"T" + std::to_string(j) + "\": \"p/" + std::to_string(k) + "_" + std::to_string(j) + ".png\"";
                x += "}}";
            }
            std::string t = kValid;
            t.replace(t.find("\"materials\": {\"wall\": \"wall_v\"}"), 0, x + "}, ");
            return parse(parse_json(t), m, why);
        };
        assert(many(kMaxExtraMaterials, 1) && !many(kMaxExtraMaterials + 1, 1) && many(kMaxExtraPictures / kMaxExtraTextures, kMaxExtraTextures) && !many(kMaxExtraPictures / kMaxExtraTextures + 1, kMaxExtraTextures));
        static_assert(kMaxExtraMaterials == 64 && kMaxExtraPictures == 64 && kMaxBlended == 30 && kMaxMoving == 8, "Nintendo's most: 57 materials, 30 blended, 8 moving");
        {   // "blend" ("alpha" or "add") and "moves_like" (a kit material): parsed, in the recipe, counted
            auto with = [&](const std::string& fields, unsigned copies = 1) {
                std::string x = "\"extra_materials\": {";
                for (unsigned k = 0; k < copies; ++k)
                    x += std::string(k ? ", " : "") + "\"m" + std::to_string(k) + "\": {\"from\": \"wall_v\", \"textures\": {\"T\": \"p/a.png\"}" + fields + "}";
                std::string t = kValid;
                t.replace(t.find("\"materials\": {\"wall\": \"wall_v\"}"), 0, x + "}, ");
                return parse(parse_json(t), m, why);
            };
            assert(with(", \"blend\": \"add\", \"moves_like\": \"lava_v\"") && m[0].rooms[0].extra_materials.at("m0").blend == "add" &&
                   m[0].rooms[0].extra_materials.at("m0").moves_like == "lava_v");
            const Value x0 = recipe(m[0], "Zaaaaaa", {{"chamber", "Zaaaaaa"}, {"other", "Zbbbbbb"}}, [](const std::string& p) { return "/pkg/" + p; })
                                 .get("rooms").array[0].get("extra_materials").get("m0");
            assert(x0.get("blend").string() == "add" && x0.get("moves_like").string() == "lava_v");
            assert(with(", \"blend\": \"alpha\"") && !with(", \"blend\": \"glow\"") && why.find("\"alpha\" or \"add\"") != std::string::npos);
            assert(!with(", \"moves_like\": \"\"") && !with(", \"moves_like\": 3"));
            assert(with(", \"blend\": \"add\"", kMaxBlended) && !with(", \"blend\": \"add\"", kMaxBlended + 1) && why.find("30 extra materials") != std::string::npos);
            assert(with(", \"moves_like\": \"lava_v\"", kMaxMoving) && !with(", \"moves_like\": \"lava_v\"", kMaxMoving + 1) && why.find("move like") != std::string::npos);
            assert(with(", \"scroll\": {\"u\": 0.5, \"wobble\": {\"v\": 0.05, \"seconds\": 2}}"));
            const auto& x = m[0].rooms[0].extra_materials.at("m0");
            assert(x.scroll && x.scroll_u == .5 && x.scroll_v == 0 && x.wobble_v == .05 && x.wobble_seconds == 2);
            const Value sc = recipe(m[0], "Zaaaaaa", {{"chamber", "Zaaaaaa"}, {"other", "Zbbbbbb"}}, [](const std::string& p) { return "/pkg/" + p; })
                                 .get("rooms").array[0].get("extra_materials").get("m0").get("scroll");
            assert(sc.get("u").number == .5 && sc.get("v").type == Value::Null && sc.get("wobble").get("seconds").number == 2 && sc.get("wobble").get("v").number == .05);
            for (const char* wrong : {"{}", "{\"u\": 0}", "{\"u\": 11}", "{\"w\": 1}", "{\"u\": 1, \"wobble\": {\"u\": 0.1}}", "{\"wobble\": {\"seconds\": 2}}",
                                      "{\"u\": 1, \"wobble\": {\"u\": 2, \"seconds\": 2}}", "{\"u\": 1, \"wobble\": {\"u\": 0.1, \"seconds\": 30}}"})
                assert(!with(std::string(", \"scroll\": ") + wrong) && why.find("scroll") != std::string::npos);
            assert(with(", \"scroll\": {\"v\": -1}", std::min(kMaxScrolling, kMaxExtraMaterials)));
            if constexpr (kMaxExtraMaterials > kMaxScrolling) assert(!with(", \"scroll\": {\"v\": -1}", kMaxScrolling + 1) && why.find("scroll") != std::string::npos);
        }
        // check: a missing picture and a size the builder refuses are errors at the extra material's field
        auto png = [](uint32_t w, uint32_t h) {
            std::vector<uint8_t> b = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R'};
            for (uint32_t v : {w, h})
                for (int k = 3; k >= 0; --k) b.push_back(uint8_t(v >> (8 * k)));
            b.insert(b.end(), {8, 6, 0, 0, 0, 0, 0, 0, 0});
            return b;
        };
        for (const auto& [lower, expect] : std::vector<std::pair<std::vector<uint8_t>, std::string>>{{{}, "missing"}, {png(100, 64), "100 x 64"}, {png(512, 512), ""},
                                                                                                {png(2048, 2048), "a packed picture (packed_textures) may be up to 4096"}}) {
            const auto probs = check(parse_json(text), [&](const std::string& p) { return p == "stage-tex/lower.png" ? lower : p == "stage-tex/brass.png" ? png(256, 256) : std::vector<uint8_t>{}; });
            unsigned found = 0;
            for (const auto& pr : probs)
                found += pr.field.rfind("rooms/0/extra_materials/", 0) == 0 && pr.field.find("/textures/Txy_koori6") != std::string::npos && pr.severity == "error" &&
                         pr.message.find(expect) != std::string::npos;
            assert(found == (expect.empty() ? 0u : 1u));  // a picture two extra materials share is checked (and counted) once
        }
        // a kit room used as it is has none
        std::string t = text;
        t.replace(t.find("\"ground\": \"assets/room.glb\""), std::strlen("\"ground\": \"assets/room.glb\""), "\"ground\": \"kit\"");
        assert(!parse(parse_json(t), m, why) && why.find("extra materials") != std::string::npos);
    }

    // phase 3: the dungeon map's title and the rooms' floors
    {
        std::string text = kValid;
        text.replace(text.find("\"music_like\": \"Cave01\","), 0, "\"map\": {\"title\": \"Hidden Keep\"}, ");
        text.replace(text.find("{\"room\": 1, \"ground\""), 1, "{\"floor\": -1, ");
        std::vector<Stage> m;
        assert(parse(parse_json(text), m, why) && m[0].map && m[0].map_title == "Hidden Keep" && m[0].rooms[1].floor == -1 && m[0].rooms[0].floor == 1);
        const Value mr = recipe(m[0], "Zaaaaaa", {{"chamber", "Zaaaaaa"}, {"other", "Zbbbbbb"}}, [](const std::string& p) { return p; });
        assert(mr.get("map_mode").number == 1 && mr.get("rooms").array[1].get("floor").number == -1);
        std::string bad = text;
        bad.replace(bad.find("\"floor\": -1"), 11, "\"floor\": 0");
        assert(!parse(parse_json(bad), m, why) && why.find("floor") != std::string::npos);
        bad = text;
        bad.replace(bad.find("\"title\""), 7, "\"name\" ");
        assert(!parse(parse_json(bad), m, why) && why.find("map") != std::string::npos);
    }

    // phase 4: Check's structured problems
    {
        // a key behind the door it opens: room 1 can't be reached
        const char* locked = R"({"stages": [{"id": "k", "template": "Cave01", "entrance": {"stage": "sea", "room": 34, "point": 1},
          "rooms": [{"room": 0, "ground": "a.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}]},
                    {"room": 1, "ground": "b.glb", "spawns": [{"point": 1, "position": {"x": 0, "y": 0, "z": 0}}],
                     "actors": [{"id": "key", "actor": "chest", "item": "small_key", "position": {"x": 0, "y": 0, "z": 0}}]}],
          "doors": [{"position": {"x": 0, "y": 0, "z": 0}, "rooms": [0, 1], "lock": "small_key"}]}]})";
        // a minimal GLB: one mesh, one primitive without UVs, one unnamed material
        auto glb = [](const std::string& json) {
            std::vector<uint8_t> b = {'g', 'l', 'T', 'F', 2, 0, 0, 0, 0, 0, 0, 0};
            std::string j = json;
            while (j.size() % 4) j += ' ';
            const uint32_t n = uint32_t(j.size());
            for (int k = 0; k < 4; ++k) b.push_back(uint8_t(n >> (8 * k)));
            for (char c : std::string("JSON")) b.push_back(uint8_t(c));
            b.insert(b.end(), j.begin(), j.end());
            return b;
        };
        const auto plain = glb(R"({"meshes":[{"name":"room","primitives":[{"attributes":{"POSITION":0},"material":0}]}],"nodes":[{"mesh":0}],"materials":[{}]})");
        const auto good = glb(R"({"meshes":[{"name":"room","primitives":[{"attributes":{"POSITION":0,"TEXCOORD_0":1},"material":0},{"attributes":{"POSITION":2,"TEXCOORD_0":3},"material":1}]}],"nodes":[{"mesh":0}],"materials":[{"name":"floor"},{"name":"wall"}]})");
        const auto probs = check(parse_json(locked), [&](const std::string& p) { return p == "a.glb" ? plain : good; });
        bool unreachable = false, no_uvs = false, unnamed = false;
        for (const auto& pr : probs) {
            unreachable |= pr.severity == "error" && pr.field == "doors/0" && pr.message.find("room 1 can't be reached") != std::string::npos;
            no_uvs |= pr.field == "rooms/0/ground" && pr.message.find("UVs") != std::string::npos;
            unnamed |= pr.field == "rooms/0/ground" && pr.message.find("no named material") != std::string::npos;
        }
        assert(unreachable && no_uvs && unnamed && probs.size() == 3);  // b.glb: UVs and two named materials, no problem
        GlbFacts f;
        assert(glb_facts(good, f) && f.visible_primitives == 2 && !f.without_uvs && f.materials.size() == 2);
        // the key in the first room: everything can be reached
        const std::string fixed = R"({"stages": [{"id": "k", "template": "Cave01", "entrance": {"stage": "sea", "room": 34, "point": 1},
          "rooms": [{"room": 0, "ground": "a.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}],
                     "actors": [{"id": "key", "actor": "chest", "item": "small_key", "position": {"x": 0, "y": 0, "z": 0}}]},
                    {"room": 1, "ground": "b.glb", "spawns": [{"point": 1, "position": {"x": 0, "y": 0, "z": 0}}]}],
          "doors": [{"position": {"x": 0, "y": 0, "z": 0}, "rooms": [0, 1], "lock": "small_key"}]}]})";
        const auto ok_probs = check(parse_json(fixed), [&](const std::string&) { return good; });
        if (!ok_probs.empty()) fprintf(stderr, "unexpected: %s\n", ok_probs[0].message.c_str());
        assert(ok_probs.empty());
        // one named material for everything (the user's graybox look): a warning
        const auto one = glb(R"({"meshes":[{"name":"room","primitives":[{"attributes":{"POSITION":0,"TEXCOORD_0":1},"material":0}]}],"nodes":[{"mesh":0}],"materials":[{"name":"Graybox"}]})");
        const auto one_probs = check(parse_json(fixed), [&](const std::string&) { return one; });
        assert(one_probs.size() == 2 && one_probs[0].message.find("one material (Graybox)") != std::string::npos);
        // the package's actors in this stage: one in a room the stage doesn't have (renumbered) is a warning naming
        // the actor, the room and the stage; one in a room it has and one in a game stage are fine
        Value placed = parse_json(fixed);
        placed["actors"] = parse_json(R"([{"id": "eel", "stage": "stage:k", "room": 2}, {"id": "crab", "stage": "stage:k", "room": 1},
                                          {"id": "gull", "stage": "sea", "room": 2}, {"id": "moth", "stage": "stage:other", "room": 2}])");
        const auto room_probs = check(placed, [&](const std::string&) { return good; });
        assert(room_probs.size() == 1 && room_probs[0].severity == "warning" && room_probs[0].stage == "k" && room_probs[0].field == "actors/0");
        assert(room_probs[0].message == "actor eel is in room 2 of stage k, which has no room 2 (its rooms: 0, 1): the actor never appears");
        assert(check(placed, [&](const std::string&) { return good; }, "other").empty());  // only the stage asked for
    }

    // phase 5: a sky stage's updraft entry, its boss room (the heart container chest, a warp that waits for it)
    // and its shader template
    {
        const std::string sky = R"({"stages": [{"id": "sky", "template": "GTower", "kind": "dungeon", "shaders": "assets/sky.wwht",
          "entrance": {"stage": "sea", "room": 44, "point": 0},
          "rooms": [
            {"room": 0, "ground": "assets/island.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 30, "z": -1500}}],
             "actors": [{"id": "boss-key", "actor": "chest", "item": "boss_key", "position": {"x": -900, "y": 30, "z": 300}}]},
            {"room": 1, "ground": "assets/arena.glb", "spawns": [{"point": 1, "position": {"x": 0, "y": 200, "z": 2650}}],
             "actors": [{"id": "heart", "actor": "chest", "item": "heart_container", "position": {"x": 0, "y": 200, "z": 4400}}]}],
          "doors": [{"position": {"x": 0, "y": 200, "z": 2400}, "angle": 180, "rooms": [0, 1], "lock": "boss"}],
          "warps": [{"id": "home", "room": 1, "position": {"x": 600, "y": 200, "z": 4300}, "size": {"x": 250, "y": 250, "z": 250}, "after": "heart"}],
          "entries": [{"id": "updraft", "stage": "sea", "room": 44, "style": "updraft", "height": 1500,
                       "position": {"x": -194845, "y": 0, "z": 315400}, "size": {"x": 400, "y": 800, "z": 400}, "to": {"room": 0, "point": 0}}]}]})";
        std::vector<Stage> out;
        std::string w;
        assert(parse(parse_json(sky), out, w));
        const Stage& st = out[0];
        assert(st.shaders == "assets/sky.wwht");
        assert(st.entries[0].style == "updraft" && st.entries[0].height == 1500);
        assert(st.warps[0].after == "heart" && st.warps[0].after_flag == 1);  // the second chest of the save group
        NativeActor na;
        assert(native_actor("chest", "", "heart_container", 1, na, w) && na.tag == "TRES" && na.name == "takara4" && (na.angle_z >> 8) == 0x08);
        auto refuse = [&](const std::string& from, const std::string& to, const std::string& part) {
            std::string text = sky;
            const size_t at = text.find(from);
            assert(at != std::string::npos);
            text.replace(at, from.size(), to);
            std::vector<Stage> o;
            std::string why2;
            const bool ok = parse(parse_json(text), o, why2);
            if (ok || why2.find(part) == std::string::npos) fprintf(stderr, "expected \"%s\", got %s \"%s\"\n", part.c_str(), ok ? "success" : "failure", why2.c_str());
            return !ok && why2.find(part) != std::string::npos;
        };
        int bad = 0;
        bad += !refuse("\"after\": \"heart\"", "\"after\": \"boss-key-x\"", "names a chest of the stage");
        bad += !refuse("\"style\": \"updraft\"", "\"style\": \"geyser\"", "style is walk, updraft or hole");
        bad += !refuse("\"height\": 1500", "\"height\": 9000", "height is 200..5000");
        bad += !refuse("\"style\": \"updraft\", \"height\": 1500", "\"height\": 1500", "only an updraft has a height");
        bad += !refuse("\"shaders\": \"assets/sky.wwht\"", "\"shaders\": \"../sky.wwht\"", "is a .wwht file in the package");
        bad += !refuse("\"shaders\": \"assets/sky.wwht\"", "\"shaders\": \"assets/sky.bin\"", "is a .wwht file in the package");
        bad += !refuse("\"item\": \"heart_container\"", "\"item\": \"heart_crystal\"", "heart_container");  // (heart_piece is a game item: gap 7)
        assert(!bad);
        // the warp's chest must be one of the stage: "after" naming a pot is refused too
        std::string pot = sky;
        pot.replace(pot.find("\"actor\": \"chest\", \"item\": \"heart_container\""), std::strlen("\"actor\": \"chest\", \"item\": \"heart_container\""), "\"actor\": \"pot\"");
        std::vector<Stage> o;
        assert(!parse(parse_json(pot), o, w) && w.find("names a chest") != std::string::npos);
    }

    // a hole into the stage: Link falls into the shaft under an opening and arrives falling ("fall" spawn only)
    {
        const std::string hole = R"({"stages": [{"id": "depths", "template": "GTower", "kind": "dungeon", "entrance": {"stage": "sea", "room": 44, "point": 0},
          "rooms": [{"room": 0, "ground": "assets/hall.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 200, "z": 1600}, "start": "fall"},
                                                                        {"point": 1, "position": {"x": 0, "y": 200, "z": 800}}]}],
          "entries": [{"id": "hole", "stage": "sea", "room": 44, "style": "hole", "position": {"x": -200400, "y": 6700, "z": 302000},
                       "size": {"x": 140, "y": 250, "z": 140}, "to": {"room": 0, "point": 0}}]}]})";
        std::vector<Stage> o;
        std::string why2;
        assert(parse(parse_json(hole), o, why2) && o[0].entries[0].style == "hole");
        std::string stand = hole;
        stand.replace(stand.find("\"to\": {\"room\": 0, \"point\": 0}"), std::strlen("\"to\": {\"room\": 0, \"point\": 0}"), "\"to\": {\"room\": 0, \"point\": 1}");
        assert(!parse(parse_json(stand), o, why2) && why2.find("isn't a \"fall\" spawn") != std::string::npos);
        std::string high = hole;
        high.replace(high.find("\"style\": \"hole\""), std::strlen("\"style\": \"hole\""), "\"style\": \"hole\", \"height\": 1500");
        assert(!parse(parse_json(high), o, why2) && why2.find("only an updraft has a height") != std::string::npos);
    }

    // the quest of a sky stage: a chest opened, a darknut defeated, an entry and a warp taken run the package's story
    // actions; the darknut gets a defeat switch of its own (from the locked doors' numbers, below them)
    {
        const std::string sky = R"({"quests": [{"id": "sky", "title": "Sky", "steps": [{"n": 1, "text": "a"}, {"n": 2, "text": "b"}, {"n": 3, "text": "c"}]}],
          "stages": [{"id": "sky", "template": "GTower", "kind": "dungeon", "entrance": {"stage": "sea", "room": 44, "point": 0},
          "rooms": [
            {"room": 0, "ground": "assets/island.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 30, "z": -1500}}],
             "actors": [{"id": "key", "actor": "chest", "item": "boss_key", "position": {"x": -900, "y": 30, "z": 300}, "then": [{"action": "quest_step", "id": "sky", "step": 2}]},
                        {"id": "guard", "actor": "darknut", "position": {"x": 0, "y": 0, "z": 0}, "then": [{"action": "quest_step", "id": "sky", "step": 3}]}]},
            {"room": 1, "ground": "assets/arena.glb", "spawns": [{"point": 1, "position": {"x": 0, "y": 200, "z": 2650}}]}],
          "doors": [{"position": {"x": 0, "y": 200, "z": 2400}, "angle": 180, "rooms": [0, 1], "lock": "boss"}],
          "warps": [{"id": "home", "room": 1, "position": {"x": 600, "y": 200, "z": 4300}, "size": {"x": 250, "y": 250, "z": 250}, "then": [{"action": "quest_done", "id": "sky"}]}],
          "entries": [{"id": "in", "stage": "sea", "room": 44, "position": {"x": 0, "y": 0, "z": 0}, "size": {"x": 400, "y": 800, "z": 400}, "to": {"room": 0, "point": 0},
                       "then": [{"action": "quest_step", "id": "sky", "step": 1}]}]}]})";
        std::vector<Stage> out;
        std::string w;
        if (!parse(parse_json(sky), out, w)) fprintf(stderr, "%s\n", w.c_str());
        assert(parse(parse_json(sky), out, w));
        const Stage& st = out[0];
        assert(!st.rooms[0].actors[0].then.empty() && st.rooms[0].actors[0].defeat_switch == 0);
        assert(st.doors[0].switch_no == kFirstDoorSwitch && st.rooms[0].actors[1].defeat_switch == kFirstDoorSwitch - 1);
        assert(!st.warps[0].then.empty() && !st.entries[0].then.empty());
        auto bad_then = [&](const std::string& from, const std::string& to, const std::string& part) {
            std::string text = sky;
            text.replace(text.find(from), from.size(), to);
            std::vector<Stage> o;
            std::string why2;
            const bool ok = parse(parse_json(text), o, why2);
            if (ok || why2.find(part) == std::string::npos) fprintf(stderr, "expected \"%s\", got %s \"%s\"\n", part.c_str(), ok ? "success" : "failure", why2.c_str());
            return !ok && why2.find(part) != std::string::npos;
        };
        int bad = 0;
        bad += !bad_then("\"step\": 2}]", "\"step\": 9}]", "undeclared quest step");
        bad += !bad_then("\"id\": \"guard\", \"actor\": \"darknut\"", "\"id\": \"guard\", \"actor\": \"pot\"", "a chest (when it is opened) or a darknut or bokoblin");
        bad += !bad_then("{\"action\": \"quest_done\", \"id\": \"sky\"}", "{\"action\": \"quest_done\", \"id\": \"other\"}", "undeclared");
        assert(!bad);
        // the darknut's defeat switch is in the recipe (its angle z, the game's own defeat switch)
        const Value r = recipe(st, "Zsky0001", {}, [](const std::string& g) { return g; });
        uint32_t z = 0;
        for (const auto& a : r.get("rooms").array[0].get("actors").array)
            if (a.get("name").string() == "Tn") z = uint32_t(a.get("angle_z").number);
        assert((z & 0xFF) == kFirstDoorSwitch - 1);
        // a bokoblin that sets a switch of the stage when it is defeated (d_a_bk's death switch, angle z): a lamp's
        // operator whose fall puts the lamp out; "then" on a bokoblin too, not both with "sets"
        std::string op = sky;
        const std::string guard = R"({"id": "guard", "actor": "darknut", "position": {"x": 0, "y": 0, "z": 0}, "then": [{"action": "quest_step", "id": "sky", "step": 3}]})";
        op.replace(op.find(guard), guard.size(), R"({"id": "guard", "actor": "bokoblin", "position": {"x": 0, "y": 0, "z": 0}, "sets": 7})");
        std::vector<Stage> o2;
        std::string w2;
        if (!parse(parse_json(op), o2, w2)) fprintf(stderr, "%s\n", w2.c_str());
        assert(parse(parse_json(op), o2, w2) && o2[0].rooms[0].actors[1].defeat_switch == 0);
        uint32_t bz = 0xFFFF;
        const Value r2 = recipe(o2[0], "Zsky0001", {}, [](const std::string& g) { return g; });
        for (const auto& a : r2.get("rooms").array[0].get("actors").array)
            if (a.get("name").string() == "Bk") bz = uint32_t(a.get("angle_z").number);
        assert((bz & 0xFF) == o2[0].rooms[0].actors[1].puzzle.sets.value && o2[0].rooms[0].actors[1].puzzle.sets.value < 0xFF);
        bad += !bad_then("\"id\": \"guard\", \"actor\": \"darknut\", \"position\": {\"x\": 0, \"y\": 0, \"z\": 0}, \"then\"",
                         "\"id\": \"guard\", \"actor\": \"bokoblin\", \"sets\": 7, \"position\": {\"x\": 0, \"y\": 0, \"z\": 0}, \"then\"", "not both");
        assert(!bad);
        // "search_events": the fortress's three searchlight catch events in the stage's list (wwhd_search_find), as a
        // caught searchlight gets them; refused when not a boolean
        {
            std::string with = sky;
            with.replace(with.find("\"kind\": \"dungeon\""), 17, "\"kind\": \"dungeon\", \"search_events\": true");
            std::vector<Stage> o;
            std::string w;
            assert(parse(parse_json(with), o, w) && o[0].search_events);
            const Value rr = recipe(o[0], "Zsky0001", {}, [](const std::string& g) { return g; });
            unsigned searches = 0;
            for (const auto& e : rr.get("events").array) searches += e.get("search").type == Value::String;
            assert(searches == 3);
            std::string bad = sky;
            bad.replace(bad.find("\"kind\": \"dungeon\""), 17, "\"kind\": \"dungeon\", \"search_events\": 1");
            assert(!parse(parse_json(bad), o, w) && w.find("search_events") != std::string::npos);
        }
        // a searchlight's operator: a bokoblin of its room within 600 units becomes the game's searchlight bokoblin (type 6,
        // d_a_bk stand2), which the lamp's own link (s_s_sub, setChildId, setBkControl) ties to it; refused when it isn't a
        // bokoblin of the room, is 6 m or more away, has no path (its way from its post), or works a second lamp
        {
            const std::string guard = "{\"id\": \"guard\", \"actor\": \"darknut\"";
            auto with_lamp = [&](const std::string& lamp, const std::string& boko) {
                std::string t = sky;
                t.replace(t.find(guard), 1, "{\"id\": \"lamp\", \"actor\": \"searchlight\", \"position\": {\"x\": 1000, \"y\": 300, \"z\": 0}, \"sets\": 5" + lamp + "}, " + boko + "{");
                return t;
            };
            const std::string boko = "{\"id\": \"keeper\", \"actor\": \"bokoblin\", \"position\": {\"x\": 1300, \"y\": 200, \"z\": 100}, \"path\": [{\"x\": 1300, \"y\": 200, \"z\": 100}, {\"x\": 1300, \"y\": 0, \"z\": 900}]}, ";
            std::vector<Stage> o;
            std::string w;
            const std::string good = with_lamp(", \"operator\": \"keeper\"", boko);
            if (!parse(parse_json(good), o, w)) fprintf(stderr, "%s\n", w.c_str());
            assert(parse(parse_json(good), o, w));
            assert(std::any_of(o[0].rooms[0].actors.begin(), o[0].rooms[0].actors.end(), [](const RoomActor& a) { return a.id == "lamp" && a.puzzle.operator_id == "keeper"; }));
            const Value rr = recipe(o[0], "Zsky0001", {}, [](const std::string& g) { return g; });
            uint32_t keeper = 0, guard_params = 0;
            for (const auto& a : rr.get("rooms").array[0].get("actors").array) {
                if (a.get("name").string() == "Bk") keeper = uint32_t(a.get("params").number);
                if (a.get("name").string() == "Tn") guard_params = uint32_t(a.get("params").number);
            }
            assert((keeper & 0xF) == kOperatorType && guard_params != 0);
            // without the operator field the same bokoblin keeps its own type
            assert(parse(parse_json(with_lamp("", boko)), o, w));
            const Value plain_recipe = recipe(o[0], "Zsky0001", {}, [](const std::string& g) { return g; });
            for (const auto& a : plain_recipe.get("rooms").array[0].get("actors").array)
                if (a.get("name").string() == "Bk") assert((uint32_t(a.get("params").number) & 0xF) != kOperatorType);
            assert(!parse(parse_json(with_lamp(", \"operator\": \"guard\"", boko)), o, w) && w.find("not a bokoblin") != std::string::npos);
            assert(!parse(parse_json(with_lamp(", \"operator\": \"nobody\"", boko)), o, w) && w.find("not a bokoblin") != std::string::npos);
            const std::string far = "{\"id\": \"keeper\", \"actor\": \"bokoblin\", \"position\": {\"x\": 1700, \"y\": 300, \"z\": 0}, \"path\": [{\"x\": 1700, \"y\": 300, \"z\": 0}, {\"x\": 1700, \"y\": 0, \"z\": 900}]}, ";
            assert(!parse(parse_json(with_lamp(", \"operator\": \"keeper\"", far)), o, w) && w.find("600 units") != std::string::npos);
            const std::string standing = "{\"id\": \"keeper\", \"actor\": \"bokoblin\", \"position\": {\"x\": 1300, \"y\": 200, \"z\": 100}}, ";
            assert(!parse(parse_json(with_lamp(", \"operator\": \"keeper\"", standing)), o, w) && w.find("needs a \"path\"") != std::string::npos);
            const std::string two = "{\"id\": \"lamp2\", \"actor\": \"searchlight\", \"position\": {\"x\": 1200, \"y\": 300, \"z\": 300}, \"sets\": 6, \"operator\": \"keeper\"}, " + boko;
            assert(!parse(parse_json(with_lamp(", \"operator\": \"keeper\"", two)), o, w) && w.find("works one searchlight") != std::string::npos);
            assert(!parse(parse_json(with_lamp(", \"operator\": 3", boko)), o, w) && w.find("operator") != std::string::npos);
            // with an enemy group in the same room (the court: its earth shutter waits for the group's Armos): the operated lamp
            // and the group stand together, the operator outside the group; an operator in a group is refused (the game moves
            // a lookout's home to its post, and a group finds its enemies by their homes)
            const std::string court = boko + "{\"id\": \"w1\", \"actor\": \"armos\", \"position\": {\"x\": -600, \"y\": 0, \"z\": -600}, \"group\": \"court\"}, "
                                      "{\"id\": \"gate\", \"actor\": \"shutter\", \"variant\": \"earth\", \"position\": {\"x\": 0, \"y\": 0, \"z\": -1200}, \"opens_when_enemies_dead\": \"court\"}, ";
            const std::string both = with_lamp(", \"operator\": \"keeper\"", court);
            if (!parse(parse_json(both), o, w)) fprintf(stderr, "%s\n", w.c_str());
            assert(parse(parse_json(both), o, w));
            uint32_t keeper_with_court = 0;
            const Value court_recipe = recipe(o[0], "Zsky0001", {}, [](const std::string& g) { return g; });
            for (const auto& a : court_recipe.get("rooms").array[0].get("actors").array)
                if (a.get("name").string() == "Bk") keeper_with_court = uint32_t(a.get("params").number);
            assert((keeper_with_court & 0xF) == kOperatorType);
            std::string grouped = court;
            grouped.replace(grouped.find("\"path\""), 0, "\"group\": \"court\", ");
            assert(!parse(parse_json(with_lamp(", \"operator\": \"keeper\"", grouped)), o, w) && w.find("can't be counted in a \"group\"") != std::string::npos);
        }
    }


    // moving platforms and traps (mod_stages_moving.h): Hmlif, Hbrf1, Hami1, Htoge1, Trap, Mtoge, Hmos
    {
        const char* mv = R"({"stages": [{
          "id": "mv", "template": "Siren", "kind": "dungeon", "entrance": {"stage": "sea", "room": 34, "point": 1},
          "rooms": [
            {"room": 0, "ground": "assets/a.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}],
             "actors": [
               {"id": "plate", "actor": "floor_switch", "sets": "lift", "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "crystal", "actor": "crystal_switch", "sets": "turn", "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "zone", "actor": "area_switch", "sets": "wall", "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "ride", "actor": "moving_platform", "path": [{"x": 1000, "y": 0, "z": 0}, {"x": 1000, "y": 500, "z": 800}], "speed": 3, "loop": true,
                "dwell_s": 2.5, "position": {"x": 100, "y": 0, "z": 200}, "angle": 90},
               {"id": "glide", "actor": "moving_platform", "path": [{"x": 0, "y": 0, "z": 900}], "smooth": true, "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "lift", "actor": "elevator", "switch": "lift", "position": {"x": 0, "y": 0, "z": 0}, "angle": 90},
               {"id": "sink", "actor": "elevator", "switch": "lift", "starts": "up", "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "floor", "actor": "rotating_platform", "switch": "turn", "position": {"x": 0, "y": 0, "z": 0}, "angle": 45},
               {"id": "flap", "actor": "rotating_platform", "switch": "turn", "axis": "horizontal", "position": {"x": 0, "y": 0, "z": 0}, "angle": 90},
               {"id": "spikes", "actor": "floor_spikes", "switch": "lift", "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "quiet", "actor": "floor_spikes", "switch": 9, "sound": false, "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "blade", "actor": "blade_trap", "to": {"x": 1200, "y": 50, "z": -300}, "speed": "fast", "position": {"x": -1200, "y": 0, "z": -300}},
               {"id": "wall", "actor": "spike_wall", "switch": "wall", "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "eye", "actor": "beamos", "range_m": 9, "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "eye2", "actor": "beamos", "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "nine", "actor": "floor_switch", "sets": 9, "position": {"x": 0, "y": 0, "z": 0}}]}
          ]
        }]})";
        std::vector<Stage> m;
        std::string w;
        if (!parse(parse_json(mv), m, w)) fprintf(stderr, "moving: %s\n", w.c_str());
        assert(parse(parse_json(mv), m, w));
        const Stage& k = m[0];
        const unsigned lift = k.switches.at("lift"), turn = k.switches.at("turn"), wall = k.switches.at("wall");
        assert(k.rooms[0].actors[5].moving.sw.value == lift);
        const Value r = recipe(k, "Zmv00000", {{"mv", "Zmv00000"}}, [](const std::string& p) { return p; });
        const auto& acts = r.get("rooms").array[0].get("actors").array;
        auto word = [&](size_t i) { return uint32_t(acts[i].get("params").number); };
        auto name = [&](size_t i) { return acts[i].get("name").string(); };
        // Hmlif: speed index 5 (3 m/s), no path switch; its path: its position, then the points; a loop; path byte 1
        assert(name(3) == "Hmlif" && word(3) == (5u << 16 | 0xFFu) && acts[3].get("path_byte").number == 1 && acts[3].get("path_loop").boolean);
        const auto& path = acts[3].get("path").array;
        assert(path.size() == 3 && path[0].array[0].number == 100 && path[0].array[2].number == 200 && path[2].array[1].number == 500);
        assert(acts[3].get("angle").number == 90);
        // its rest (dwell_s 2.5): 25 tenths in each point's fourth byte (the port's hook waits 75 frames at each stop)
        for (const auto& q : path) assert(q.array[3].number == 25);
        assert(k.rooms[0].actors[3].moving.dwell == 2.5 && platform_dwell_frames(25) == 75);
        for (const auto& q : acts[4].get("path").array) assert(q.array[3].number == 0);  // none given: no rest
        // smooth (bit 31), the default speed 2 m/s (index 3), back and forth (no loop flag)
        assert(word(4) == (1u << 31 | 3u << 16 | 0xFFu) && acts[4].get("path_loop").type == Value::Null && acts[4].get("path").array.size() == 2);
        // Hbrf1: no event (0xFF at p >> 16), type 1 (rises on the switch) / 0 (sinks), its switch
        assert(name(5) == "Hbrf1" && word(5) == (0xFFu << 16 | 1u << 8 | lift) && word(6) == (0xFFu << 16 | lift));
        // Hami1: the vertical axis (1 at p >> 8), heading 0; the horizontal one standing (angle x -90 degrees), its heading kept
        assert(name(7) == "Hami1" && word(7) == (1u << 8 | turn) && acts[7].get("angle").number == 0);
        assert(word(8) == turn && uint32_t(acts[8].get("angle_x").number) == 0xC000 && acts[8].get("angle").number == 90);
        // Htoge1: sound (1 at p >> 8) and its switch; a silent one on a numbered switch
        assert(name(9) == "Htoge1" && word(9) == (1u << 8 | lift) && word(10) == 9u);
        // Trap: speed type 1 at p >> 8, path byte 0; its line at its own height
        assert(name(11) == "Trap" && word(11) == (1u << 8) && acts[11].get("path_byte").number == 0);
        assert(acts[11].get("path").array[1].array[0].number == 1200 && acts[11].get("path").array[1].array[1].number == 0);
        // Mtoge: its switch
        assert(name(12) == "SMtoge" && word(12) == wall);
        // Hmos type 0: range (9 - 5) m steps, default 7 m; no drop
        assert(name(13) == "Hmos1" && word(13) == 4u && word(14) == 2u && uint32_t(acts[13].get("angle_z").number) == 0x1FFF);
        // Check: all switches set and read; no spike wall warning (the switch after "wall" is unused)
        std::vector<uint8_t> none;
        int errors = 0;
        for (const auto& pr : check(parse_json(mv), [&](const std::string&) { return none; }))
            if (pr.field.find("ground") == std::string::npos && (pr.severity == "error" || pr.message.find("spike_wall") != std::string::npos))
                errors++, fprintf(stderr, "unexpected: %s %s\n", pr.field.c_str(), pr.message.c_str());
        assert(!errors);
        // refusals
        auto refuse = [&](const std::string& from, const std::string& to, const std::string& part) {
            std::string text = mv;
            const size_t at = text.find(from);
            assert(at != std::string::npos);
            text.replace(at, from.size(), to);
            std::vector<Stage> o;
            std::string why2;
            const bool ok = parse(parse_json(text), o, why2);
            if (ok || why2.find(part) == std::string::npos) fprintf(stderr, "expected \"%s\", got %s \"%s\"\n", part.c_str(), ok ? "success" : "failure", why2.c_str());
            return !ok && why2.find(part) != std::string::npos;
        };
        int bad = 0;
        bad += !refuse("\"actor\": \"elevator\", \"switch\": \"lift\", \"position\"", "\"actor\": \"elevator\", \"position\"", "needs \"switch\"");
        bad += !refuse("\"actor\": \"floor_spikes\", \"switch\": \"lift\"", "\"actor\": \"floor_spikes\"", "wind tag");
        bad += !refuse("\"speed\": 3", "\"speed\": 5", "0.5 to 4.5");
        bad += !refuse("\"path\": [{\"x\": 0, \"y\": 0, \"z\": 900}], ", "", "needs \"path\"");
        bad += !refuse("\"speed\": \"fast\"", "\"speed\": \"slow\"", "normal, fast, fastest");
        bad += !refuse("\"to\": {\"x\": 1200, \"y\": 50, \"z\": -300}, ", "", "needs \"to\"");
        bad += !refuse("\"range_m\": 9", "\"range_m\": 40", "5 to 30");
        bad += !refuse("\"starts\": \"up\"", "\"starts\": \"top\"", "down, up");
        bad += !refuse("\"axis\": \"horizontal\"", "\"axis\": \"diagonal\"", "vertical, horizontal");
        bad += !refuse("\"actor\": \"spike_wall\", \"switch\": \"wall\"", "\"actor\": \"spike_wall\", \"switch\": \"wall\", \"sets\": \"x\"", "not a field of a spike_wall");
        bad += !refuse("\"actor\": \"beamos\", \"range_m\": 9", "\"actor\": \"beamos\", \"switch\": 3", "not a field of a beamos");
        bad += !refuse("\"actor\": \"crystal_switch\", \"sets\": \"turn\"", "\"actor\": \"crystal_switch\", \"sets\": \"turn\", \"switch\": 4", "moving platforms and traps");
        bad += !refuse("\"loop\": true", "\"loop\": 1", "true or false");
        bad += !refuse("\"dwell_s\": 2.5", "\"dwell_s\": 10.5", "0 to 10");
        bad += !refuse("\"dwell_s\": 2.5", "\"dwell_s\": -1", "0 to 10");
        bad += !refuse("\"dwell_s\": 2.5", "\"dwell_s\": 1.25", "steps of 0.1");
        bad += !refuse("\"dwell_s\": 2.5", "\"dwell_s\": \"2\"", "0 to 10");
        bad += !refuse("\"smooth\": true", "\"smooth\": true, \"dwell_s\": 1", "no \"dwell_s\"");
        bad += !refuse("\"actor\": \"beamos\", \"range_m\": 9", "\"actor\": \"beamos\", \"dwell_s\": 1", "not a field of a beamos");
        bad += !refuse("\"actor\": \"crystal_switch\", \"sets\": \"turn\"", "\"actor\": \"crystal_switch\", \"sets\": \"turn\", \"dwell_s\": 1", "moving platforms and traps");
        {  // a smooth platform with no rest is fine; 0 and 10 are the ends of the range
            std::string text = mv;
            text.replace(text.find("\"smooth\": true"), 14, "\"smooth\": true, \"dwell_s\": 0");
            text.replace(text.find("\"dwell_s\": 2.5"), 14, "\"dwell_s\": 10");
            std::vector<Stage> o;
            std::string why2;
            assert(parse(parse_json(text), o, why2) && o[0].rooms[0].actors[3].moving.dwell == 10 && platform_dwell_tenths(10) == 100);
        }
        {  // coming to rest: on at the slow speed, then exactly on the point
            float pos[3] = {0, 0, 0};
            const float target[3] = {30, 0, 40};
            assert(!platform_arrive(pos, target, 20) && std::fabs(pos[0] - 12) < 1e-4f && std::fabs(pos[2] - 16) < 1e-4f);
            assert(!platform_arrive(pos, target, 20) && std::fabs(pos[0] - 24) < 1e-4f);
            assert(platform_arrive(pos, target, 20) && pos[0] == 30 && pos[1] == 0 && pos[2] == 40);
            assert(platform_arrive(pos, target, 0));  // already there
            float stuck[3] = {0, 0, 0};
            assert(!platform_arrive(stuck, target, 0) && stuck[0] == 0);
        }
        bad += !refuse("\"actor\": \"floor_spikes\", \"switch\": 9", "\"actor\": \"floor_spikes\", \"switch\": 70", "0..63");
        assert(!bad);
        // Check: a spike wall whose next switch is in use; a driven kind whose switch nothing sets
        {
            std::string text = mv;
            text.replace(text.find("\"sets\": 9"), 9, "\"sets\": \"wall2\"");
            text.replace(text.find("\"switch\": 9"), 11, "\"switch\": \"wall2\"");
            text.replace(text.find("\"rooms\": ["), 10, "\"switches\": {\"wall\": 20, \"wall2\": 21}, \"rooms\": [");
            bool warned = false;
            for (const auto& pr : check(parse_json(text), [&](const std::string&) { return none; }))
                warned |= pr.message.find("spike_wall wall") != std::string::npos && pr.message.find("stays down") == std::string::npos &&
                          pr.message.find("keeps it down") != std::string::npos;
            assert(warned);
            std::string orphan = mv;
            orphan.replace(orphan.find("\"switch\": \"turn\", \"axis\""), 16, "\"switch\": \"tunr\"");
            bool missing = false;
            for (const auto& pr : check(parse_json(orphan), [&](const std::string&) { return none; }))
                missing |= pr.severity == "error" && pr.message.find("rotating_platform flap waits for switch \"tunr\"") != std::string::npos;
            assert(missing);
        }
    }

    // the puzzle kit: named switches, crystal and floor switches, torches, AND, area switches, fire, lava flames,
    // switch chests and the new doors (mod_stages_puzzle.h)
    {
        const char* kit = R"({"stages": [{
          "id": "kit", "template": "M_NewD2", "kind": "dungeon", "entrance": {"stage": "sea", "room": 34, "point": 1},
          "switches": {"pinned": 40},
          "rooms": [
            {"room": 0, "ground": "assets/a.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}],
             "actors": [
               {"id": "crystal", "actor": "crystal_switch", "sets": "crystal-on", "seconds": 5, "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "torch", "actor": "torch", "sets": "torch-lit", "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "and", "actor": "and_switch", "inputs": ["crystal-on", "torch-lit"], "sets": "chest-appears", "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "prize", "actor": "chest", "item": "hookshot", "appears_on_switch": "chest-appears", "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "plate", "actor": "floor_switch", "sets": "pinned", "stays_down": false, "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "heavy", "actor": "floor_switch", "sets": 7, "weight": "heavy", "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "zone", "actor": "area_switch", "sets": "shortcut", "radius": 330, "height": 400, "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "fire", "actor": "fire", "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "flame", "actor": "lava_flame", "timing": "b", "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "lamp", "actor": "torch", "style": "wall", "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "glow", "actor": "light", "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "rupees", "actor": "chest", "item": "purple_rupee", "locked_until_switch": 7, "position": {"x": 0, "y": 0, "z": 0}}]},
            {"room": 1, "ground": "assets/b.glb", "spawns": [{"point": 1, "position": {"x": 0, "y": 0, "z": 0}}],
             "actors": [{"id": "boko", "actor": "bokoblin", "position": {"x": 0, "y": 0, "z": 0}},
                        {"id": "reward", "actor": "chest", "item": "boss_key", "appears_when_enemies_dead": true, "position": {"x": 0, "y": 0, "z": 0}}]}
          ],
          "doors": [{"position": {"x": 0, "y": 0, "z": 0}, "rooms": [1, 0], "lock": "enemies"},
                    {"position": {"x": 0, "y": 0, "z": 0}, "rooms": [0, 1], "back_switch": "shortcut"},
                    {"position": {"x": 0, "y": 0, "z": 0}, "rooms": [0], "lock": "sealed"},
                    {"position": {"x": 0, "y": 0, "z": 0}, "rooms": [0, 1], "lock": "shutter", "switch": "pinned"}]
        }]})";
        std::vector<Stage> m;
        std::string w;
        if (!parse(parse_json(kit), m, w)) fprintf(stderr, "kit: %s\n", w.c_str());
        assert(parse(parse_json(kit), m, w));
        const Stage& k = m[0];
        // names: the pinned one keeps its number, the AND's inputs get a row starting above 0, the others the lowest free
        assert(k.switches.at("pinned") == 40);
        const unsigned c = k.switches.at("crystal-on"), t = k.switches.at("torch-lit");
        assert(c >= 1 && t == c + 1 && k.switches.at("chest-appears") != c && k.switches.at("chest-appears") != t && k.switches.at("chest-appears") != 7);
        const auto& a0 = k.rooms[0].actors;
        assert(a0[0].puzzle.hold.value == k.switches.at("chest-appears"));  // a timed crystal feeding an AND holds once the AND is done
        const Value r = recipe(k, "Zkit0000", {{"kit", "Zkit0000"}}, [](const std::string& p) { return p; });
        const auto& acts = r.get("rooms").array[0].get("actors").array;
        auto word = [&](size_t i) { return uint32_t(acts[i].get("params").number); };
        // SW_HIT0: timer 10 half-seconds at (p >> 20), no event, its switch; the hold switch in angle z
        assert(acts[0].get("name").string() == "SW_HIT0" && word(0) == (10u << 20 | 0xFF00u | c) &&
               uint32_t(acts[0].get("angle_z").number) == k.switches.at("chest-appears"));
        // bonbori: its switch at the top byte, no hold, burns for good, the iron stand without the event (0xC3), a scaled entry
        assert(acts[1].get("name").string() == "bonbori" && acts[1].get("tag").string() == "SCOB" && word(1) == (t << 24 | 0xFFFFC3u) &&
               acts[1].get("scale").array.size() == 3);
        // AND_SW0: sets, first input, once, count
        assert(acts[2].get("name").string() == "AND_SW0" && word(2) == (k.switches.at("chest-appears") << 24 | c << 16 | 2u) &&
               uint32_t(acts[2].get("angle_x").number) == 0xFF);
        // the chest appears on its switch (func 1, switch at p >> 12), the Hookshot (0x2F) in the big chest
        assert(acts[3].get("name").string() == "takara3" && (word(3) & 0x7F) == 1 && ((word(3) >> 12) & 0xFF) == k.switches.at("chest-appears") &&
               ((word(3) >> 20) & 15) == 2 && (uint32_t(acts[3].get("angle_z").number) >> 8) == 0x2F);
        // Kbota_A: type 1 (only while pressed) / 3 (heavy), the switch at p >> 8, no event
        assert(acts[4].get("name").string() == "Kbota_A" && word(4) == (1u << 24 | 40u << 8 | 0xFF) && word(5) == (3u << 24 | 7u << 8 | 0xFF));
        // SW_C00: once (type 3), no enabling switch; radius (330 - 30) / 10, height 400 / 10
        assert(acts[6].get("name").string() == "SW_C00" && word(6) == (3u << 16 | 0xFF00u | k.switches.at("shortcut")) &&
               acts[6].get("scale").array[0].number == 30 && acts[6].get("scale").array[1].number == 40);
        // Fire: burns for good (no switch), Dragon Roost's shape and sound, chest bit 31
        assert(acts[7].get("name").string() == "Fire" && word(7) == (0xFu << 20 | 31u << 12 | 0xF00u | 0xFFu));
        assert(acts[8].get("name").string() == "Yfire00" && word(8) == 0x80FF7FAAu);
        assert(acts[9].get("name").string() == "bonbori" && word(9) == 0xFFFFFFC1u && word(10) == 0xFFFFFF02u);  // always lit; the light only
        // locked until switch 7 (func 3), a purple rupee in the small chest
        assert((word(11) & 0x7F) == 3 && ((word(11) >> 12) & 0xFF) == 7 && (uint32_t(acts[11].get("angle_z").number) >> 8) == 0x05 &&
               acts[11].get("name").string() == "takara2");
        // the enemies chest sets a switch of its own from the top (func 2)
        const auto& reward = r.get("rooms").array[1].get("actors").array[1];
        assert((uint32_t(reward.get("params").number) & 0x7F) == 2 && ((uint32_t(reward.get("params").number) >> 12) & 0xFF) >= 0x40);
        // doors: enemies (type 2, its own switch), back bars (switch at p >> 20), sealed (one room, a switch that never
        // comes on), a shutter on a named switch
        const auto& doors = r.get("doors").array;
        auto dw = [&](size_t i) { return uint32_t(doors[i].get("params").number); };
        assert(((dw(0) >> 8) & 15) == 2 && (dw(0) & 0xFF) >= 0x40 && (dw(0) & 0xFF) < 0x80 && ((dw(0) >> 20) & 0xFF) == 0xFF);
        assert(((dw(1) >> 8) & 15) == 0 && (dw(1) & 0xFF) == 0xFF && ((dw(1) >> 20) & 0xFF) == k.switches.at("shortcut"));
        assert((dw(2) & 0xFF) == kNeverSwitch && doors[2].get("rooms").array[0].number == doors[2].get("rooms").array[1].number);
        assert((dw(3) & 0xFF) == 40 && ((dw(3) >> 8) & 15) == 0);
        // check: every consumer has a producer here; the AND's output read by the chest
        std::vector<uint8_t> none;
        int errors = 0;
        for (const auto& pr : check(parse_json(kit), [&](const std::string&) { return none; }))
            if (pr.severity == "error" && pr.field.find("ground") == std::string::npos) errors++, fprintf(stderr, "unexpected: %s %s\n", pr.field.c_str(), pr.message.c_str());
        assert(!errors);

        // refusals
        auto refuse = [&](const std::string& from, const std::string& to, const std::string& part) {
            std::string text = kit;
            const size_t at = text.find(from);
            assert(at != std::string::npos);
            text.replace(at, from.size(), to);
            std::vector<Stage> o;
            std::string why2;
            const bool ok = parse(parse_json(text), o, why2);
            if (ok || why2.find(part) == std::string::npos) fprintf(stderr, "expected \"%s\", got %s \"%s\"\n", part.c_str(), ok ? "success" : "failure", why2.c_str());
            return !ok && why2.find(part) != std::string::npos;
        };
        int bad = 0;
        bad += !refuse("\"sets\": 7, \"weight\"", "\"sets\": 64, \"weight\"", "0..63");                            // out of range
        bad += !refuse("\"sets\": 7, \"weight\"", "\"sets\": \"Big Door\", \"weight\"", "a switch: a name");     // not a name
        bad += !refuse("\"switches\": {\"pinned\": 40}", "\"switches\": {\"pinned\": 40, \"other\": 40}", "same number");  // duplicate numbers
        bad += !refuse("\"weight\": \"heavy\"", "\"weight\": \"heavy\", \"stays_down\": false", "heavy floor switch");
        bad += !refuse("\"weight\": \"heavy\"", "\"weight\": \"heavy\", \"scale\": 4", "1 to 3");                     // a floor switch's size
        {   // a larger plate: Kbota_A in the scaled-actor table, x and z scaled (tenths), its height kept
            std::string text = kit;
            const std::string from = "\"sets\": \"pinned\", \"stays_down\": false";
            text.replace(text.find(from), from.size(), from + ", \"scale\": 2");
            std::vector<Stage> o;
            std::string why2;
            assert(parse(parse_json(text), o, why2));
            const Value r2 = recipe(o[0], "Zkit0000", {{"kit", "Zkit0000"}}, [](const std::string& p) { return p; });
            const auto& plate = r2.get("rooms").array[0].get("actors").array[4];
            assert(plate.get("name").string() == "Kbota_A" && plate.get("tag").string() == "SCOB" && plate.get("scale").array.size() == 3 &&
                   plate.get("scale").array[0].number == 20 && plate.get("scale").array[1].number == 10 && plate.get("scale").array[2].number == 20);
            assert(acts[4].get("tag").string() == "ACTR");  // the game's size stays in the plain table
        }
        bad += !refuse("\"inputs\": [\"crystal-on\", \"torch-lit\"], ", "", "needs \"inputs\"");
        bad += !refuse("\"inputs\": [\"crystal-on\", \"torch-lit\"]", "\"inputs\": [\"crystal-on\", \"crystal-on\"]", "twice");
        bad += !refuse("\"actor\": \"lava_flame\", \"timing\": \"b\"", "\"actor\": \"lava_flame\", \"sets\": \"x\"", "not a field of a lava_flame");
        bad += !refuse("\"item\": \"hookshot\"", "\"item\": \"master_sword\"", "one of the game's items");
        bad += !refuse("\"appears_on_switch\": \"chest-appears\"", "\"appears_on_switch\": \"chest-appears\", \"locked_until_switch\": 7", "one of them");
        bad += !refuse("\"rooms\": [0], \"lock\": \"sealed\"", "\"rooms\": [0], \"lock\": \"sealed\", \"back_switch\": 3", "no back bars");
        bad += !refuse("\"rooms\": [0], \"lock\": \"sealed\"", "\"rooms\": [5]", "two different rooms");
        bad += !refuse("\"actor\": \"fire\", \"position\"", "\"actor\": \"fire\", \"timing\": \"a\", \"position\"", "not a field of a fire");
        bad += !refuse("\"sets\": \"torch-lit\"", "\"sets\": \"torch-lit\", \"lit\": true", "starts unlit");
        // AND inputs given numbers not in a row
        bad += !refuse("\"inputs\": [\"crystal-on\", \"torch-lit\"]", "\"inputs\": [3, 5]", "in a row");
        bad += !refuse("\"inputs\": [\"crystal-on\", \"torch-lit\"]", "\"inputs\": [0, 1]", "start at switch 0");
        assert(!bad);

        // check: a consumer whose switch nothing sets (an unknown name, a typo), a producer nothing reads, an enemies door
        // in a room without enemies
        std::string typo = kit;
        typo.replace(typo.find("\"appears_on_switch\": \"chest-appears\""), std::strlen("\"appears_on_switch\": \"chest-appears\""), "\"appears_on_switch\": \"chest-apears\"");
        typo.replace(typo.find("\"rooms\": [1, 0], \"lock\": \"enemies\""), std::strlen("\"rooms\": [1, 0], \"lock\": \"enemies\""), "\"rooms\": [0, 1], \"lock\": \"enemies\"");
        typo.replace(typo.find("\"sets\": 7, \"weight\""), std::strlen("\"sets\": 7, \"weight\""), "\"sets\": 8, \"weight\"");
        bool unknown = false, unread = false, no_enemies = false;
        for (const auto& pr : check(parse_json(typo), [&](const std::string&) { return none; })) {
            unknown |= pr.severity == "error" && pr.field == "rooms/0/actors/3" && pr.message.find("\"chest-apears\"") != std::string::npos &&
                       pr.message.find("nothing in the stage sets it") != std::string::npos && pr.message.find("\"chest-appears\"") != std::string::npos;
            unread |= pr.severity == "warning" && pr.field == "rooms/0/actors/5" && pr.message.find("switch 8, which nothing reads") != std::string::npos;
            no_enemies |= pr.severity == "warning" && pr.field == "doors/0" && pr.message.find("has none") != std::string::npos;
        }
        if (!(unknown && unread && no_enemies)) for (const auto& pr : check(parse_json(typo), [&](const std::string&) { return none; })) fprintf(stderr, "%s %s %s\n", pr.severity.c_str(), pr.field.c_str(), pr.message.c_str());
        assert(unknown && unread && no_enemies);
        // a bare number nothing sets
        std::string bare = kit;
        bare.replace(bare.find("\"locked_until_switch\": 7"), std::strlen("\"locked_until_switch\": 7"), "\"locked_until_switch\": 9");
        bool bare_unset = false;
        for (const auto& pr : check(parse_json(bare), [&](const std::string&) { return none; }))
            bare_unset |= pr.severity == "error" && pr.field == "rooms/0/actors/11" && pr.message.find("switch 9") != std::string::npos;
        assert(bare_unset);

        // the allocator alone: two ANDs sharing an input in the same place; an input that can't fit both rows
        {
            SwitchRef a{"a"}, b{"b"}, c2{"c"}, a2{"a"}, d{"d"};
            SwitchPlan plan;
            plan.rows = {{&a, &b}, {&a2, &d}};
            plan.refs = {&a, &b, &a2, &d, &c2};
            std::map<std::string, unsigned> names;
            std::string why2;
            assert(!allocate_switches(plan, names, why2) && why2.find("in a row") != std::string::npos);  // "a" can't start both rows
            SwitchRef e{"e"}, f{"f"};
            SwitchPlan ok;
            ok.pinned = {{"e", 1}};
            ok.rows = {{&e, &f}};
            ok.refs = {&e, &f, &c2};
            assert(allocate_switches(ok, names, why2) && e.value == 1 && f.value == 2 && c2.value == 0);
        }
        // the lava glow's path: a grid over the area, at most 59 points and a copy of the first
        for (const auto& [sx, sz] : std::vector<std::pair<double, double>>{{100, 100}, {2000, 1240}, {25500, 25500}, {25500, 100}}) {
            const auto path = lava_path(10, -315, 20, sx, sz);
            assert(path.size() >= 2 && path.size() <= 60 && path[0][3] == 1 && path.back()[0] == path[0][0]);
            for (const auto& q : path) assert(std::fabs(q[0] - 10) <= sx / 2 && std::fabs(q[2] - 20) <= sz / 2 && q[1] == -315);
        }
    }
    // the decorations and ambient effects (mod_stages_decor.h): the variants' words, scale, the weather cylinder,
    // fireflies, a light's brightness, the per-room limits and Check's heat-haze template warning
    {
        // every variant has a word and a known collision; Nintendo's own words where the game's rooms place the actor
        std::set<std::string> seen;
        for (const auto& d : kDecorVariants) {
            assert(decor_kind(d.kind) && seen.insert(std::string(d.kind) + "/" + d.variant).second && std::strlen(d.name) <= 8);
            const std::string col = d.collision;
            assert(col == "solid" || col == "body" || col == "none");
            assert(d.scale_max == 0 || (d.scale_min > 0 && d.scale_min < 1 && d.scale_max >= 1 && d.scale_default >= d.scale_min && d.scale_default <= d.scale_max));
            DecorNative n;
            std::string w;
            assert(decor_native(d.kind, d.variant, DecorFields{}, n, w) && n.name == d.name);
        }
        DecorNative n;
        std::string w;
        assert(decor_native("decoration", "water_jar", {}, n, w) && n.name == "Kmtub" && n.params == 0x727FFF3Fu && n.tag == "ACTR" && n.angle_z == 0x00FF);
        assert(decor_native("decoration", "skull", {}, n, w) && n.name == "Odokuro" && n.params == 0x757FFF3Fu);
        assert(decor_native("decoration", "crate", {}, n, w) && n.name == "Kkiba" && (n.params >> 31) == 1 && ((n.params >> 24) & 15) == 0 &&
               ((n.params >> 8) & 0xFF) == 0xFF && n.angle_z == 0xFFFF);  // no buoy, no switch, no path
        assert(decor_native("decoration", "pennant", {}, n, w) && n.name == "TrFlag" && n.params == 0);
        assert(!decor_native("decoration", "dragon", {}, n, w) && w.find("knight_statue") != std::string::npos);
        DecorFields big;
        big.scale = 1.5;
        assert(decor_native("decoration", "tapestry", big, n, w) && n.tag == "SCOB" && n.scale[0] == 15 && n.scale[1] == 15 && n.scale[2] == 15);
        assert(decor_native("decoration", "tapestry", {}, n, w) && n.tag == "ACTR");  // the game's own size stays in the plain table
        // the weather tag: mode 1 (radius scale x * 500), height scale y * 5000, no switch, no tint, the effect in byte 1
        DecorFields area;
        area.radius = 12, area.height = 8;
        assert(decor_native("ambient", "snow", area, n, w) && n.name == "ky_tag0" && n.tag == "SCOB" && n.angle_z == 1 && n.angle_x == 0x00FF);
        assert((n.params & 0xFF) == 0xFF && ((n.params >> 8) & 0xFF) == 2 && (n.params >> 24) == 1 && ((n.params >> 16) & 0xFF) == 24);
        assert(n.scale[0] == 24 && n.scale[2] == 24 && n.scale[1] == 2);  // 24 * 50 = 1200 units; 2 * 500 = 1000 >= 800
        assert(decor_native("ambient", "dust", area, n, w) && ((n.params >> 8) & 0xFF) == 6);
        DecorFields flies;
        flies.count = 6;
        assert(decor_native("ambient", "fireflies", flies, n, w) && n.name == "ho" && n.params == 5);
        assert(decor_needs_template("heat_shimmer", "") && !decor_needs_template("ambient", "snow"));
        assert(!decor_variant("ambient", "steam") && !decor_variant("ambient", "fog") && !decor_variant("decoration", "shelf"));  // not shown in a mod stage in the test

        auto room = [](const std::string& actors) {
            return R"({"stages": [{"id": "deco", "template": "M_NewD2", "entrance": {"stage": "sea", "room": 34, "point": 1},
              "rooms": [{"room": 0, "ground": "assets/a.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}], "actors": [)" +
                   actors + "]}]}]}";
        };
        auto at = [](const std::string& id, const std::string& kind, const std::string& more) {
            return "{\"id\": \"" + id + "\", \"actor\": \"" + kind + "\", " + more + (more.empty() ? "" : ", ") + "\"position\": {\"x\": 0, \"y\": 0, \"z\": 0}}";
        };
        const std::string good = at("s", "decoration", "\"variant\": \"knight_statue\", \"angle\": 90") + "," +
                                 at("t", "decoration", "\"variant\": \"tapestry\", \"scale\": 1.5") + "," +
                                 at("snow", "ambient", "\"variant\": \"snow\", \"radius_m\": 12, \"height_m\": 8") + "," +
                                 at("ff", "ambient", "\"variant\": \"fireflies\", \"count\": 6") + "," +
                                 at("glow", "light", "\"brightness\": 2.5");
        std::vector<Stage> m;
        if (!parse(parse_json(room(good)), m, w)) fprintf(stderr, "deco: %s\n", w.c_str());
        assert(parse(parse_json(room(good)), m, w));
        const Value r = recipe(m[0], "Zdeco000", {{"deco", "Zdeco000"}}, [](const std::string& p) { return p; });
        const auto& acts = r.get("rooms").array[0].get("actors").array;
        assert(acts.size() == 5 && acts[0].get("name").string() == "zouK" && acts[0].get("tag").string() == "SCOB" && acts[0].get("angle").number == 90 &&
               acts[0].get("scale").array[0].number == 5);  // the knight statue's own default size
        assert(acts[1].get("name").string() == "Mcrtn" && acts[1].get("tag").string() == "SCOB" && acts[1].get("scale").array[0].number == 15);
        assert(acts[2].get("name").string() == "ky_tag0" && acts[2].get("scale").array[0].number == 24 && uint32_t(acts[2].get("angle_z").number) == 1);
        assert(acts[3].get("name").string() == "ho" && uint32_t(acts[3].get("params").number) == 5);
        assert(acts[4].get("name").string() == "bonbori" && acts[4].get("scale").array[0].number == 25);  // light power follows scale x
        // refusals
        auto refused = [&](const std::string& actors, const std::string& part) {
            std::vector<Stage> o;
            std::string why2;
            const bool ok = parse(parse_json(room(actors)), o, why2);
            if (ok || why2.find(part) == std::string::npos) fprintf(stderr, "expected \"%s\", got %s \"%s\"\n", part.c_str(), ok ? "success" : "failure", why2.c_str());
            return !ok && why2.find(part) != std::string::npos;
        };
        int bad = 0;
        bad += !refused(at("x", "decoration", ""), "needs \"variant\"");
        bad += !refused(at("x", "decoration", "\"variant\": \"dragon\""), "unknown variant");
        bad += !refused(at("x", "ambient", "\"variant\": \"crate\""), "unknown variant");
        bad += !refused(at("x", "decoration", "\"variant\": \"crate\", \"scale\": 2.5"), "0.4 to 2");
        bad += !refused(at("x", "decoration", "\"variant\": \"pillar\", \"scale\": 2"), "has no \"scale\"");
        bad += !refused(at("x", "decoration", "\"variant\": \"tapestry\", \"scale\": 3"), "0.5 to 2");
        bad += !refused(at("x", "decoration", "\"variant\": \"crate\", \"radius_m\": 3"), "field of an ambient effect");
        bad += !refused(at("x", "ambient", "\"variant\": \"fireflies\", \"radius_m\": 3"), "snow or dust area");
        bad += !refused(at("x", "ambient", "\"variant\": \"snow\", \"count\": 3"), "for fireflies");
        bad += !refused(at("x", "ambient", "\"variant\": \"fireflies\", \"count\": 17"), "1 to 16");
        bad += !refused(at("x", "ambient", "\"variant\": \"snow\", \"radius_m\": 200"), "1 to 120");
        bad += !refused(at("x", "light", "\"brightness\": 4"), "0.5 to 3");
        bad += !refused(at("x", "torch", "\"brightness\": 2"), "not a field of a torch");
        bad += !refused(at("a", "ambient", "\"variant\": \"snow\"") + "," + at("b", "ambient", "\"variant\": \"dust\""), "one snow or dust");
        {   // five ambient effects (the heat haze counts) and 25 decorations are refused; a full room and 24 decorations are not
            std::string five, many, full;
            for (int i = 0; i < 4; ++i) five += at("f" + std::to_string(i), "ambient", "\"variant\": \"fireflies\"") + ",";
            bad += !refused(five + at("h", "heat_shimmer", ""), "up to 4 ambient effects");
            for (int i = 0; i < 25; ++i) many += (i ? "," : "") + at("d" + std::to_string(i), "decoration", "\"variant\": \"skull\"");
            bad += !refused(many, "up to 24 decorations");
            // a room of 474 points whose actors fit the game's tables (200 pots, 190 lights, 84 trees)
            for (unsigned i = 0; i < 200; ++i) full += at("p" + std::to_string(i), "pot", "") + ",";
            for (unsigned i = 0; i < 190; ++i) full += at("l" + std::to_string(i), "light", "") + ",";
            for (unsigned i = 0; i < 84; ++i) full += at("t" + std::to_string(i), "tree", "\"variant\": \"bushy\"") + ",";
            for (int i = 0; i < 24; ++i) full += (i ? "," : "") + at("d" + std::to_string(i), "decoration", "\"variant\": \"skull\"");
            std::vector<Stage> o;
            assert(parse(parse_json(room(full)), o, w));
            // the room's budget (room_actor_budget.h): points by kind, and a message with what they went on
            auto many_of = [&](unsigned n, const std::string& kind) {
                std::string t;
                for (unsigned i = 0; i < n; ++i) t += (i ? "," : "") + at(kind + std::to_string(i), kind, "");
                return t;
            };
            auto takes = [&](const std::string& list) { return parse(parse_json(room(list)), o, w); };
            static_assert(room_budget::kRoomPoints == 474, "Nintendo's fullest room places 474 actors");
            static_assert(room_budget::kRoomPoints >= 16 * room_budget::kHeaviest, "a room of 16 of any kind (the limit before the points) must stay valid");
            assert(takes(many_of(64, "pot")) && takes(many_of(32, "chuchu")) && takes(many_of(16, "darknut")) && takes(many_of(16, "bokoblin")));
            assert(takes(many_of(240, "pot")) && takes(many_of(48, "wizzrobe")) && takes(many_of(57, "darknut")));
            // one point more than a room holds; then the game's tables and heaps (room_actor_budget.h Shared), one room alone
            std::string over;
            for (unsigned i = 0; i < 191; ++i) over += at("l" + std::to_string(i), "light", "") + ",";
            bad += !refused(over + many_of(142, "bokoblin"), "take 759 points of the 474 a room holds");
            bad += !refused(many_of(119, "bokoblin"), "take 476 points of the 474 a room holds (119 bokoblin x 4)");
            bad += !refused(many_of(241, "pot"), "bodies 241 of 240");
            bad += !refused(many_of(49, "wizzrobe"), "actor heap 8.6 of 8.5 MiB");
            bad += !refused(many_of(58, "darknut"), "targets 754 of 752");
            assert(takes(over + many_of(2, "pot")));  // 191 lights fit
            bad += !refused(over + at("l191", "light", "") + "," + at("l192", "light", ""), "lights 193 of 192");
            // the rooms loaded together: refused when they need more of the game's tables or heaps than it has
            auto joined = [&](unsigned pots) {
                auto m = parse_json(room(many_of(pots, "pot")));
                auto& s = m["stages"].array[0];
                for (int r = 1; r < 4; ++r) {
                    auto copy = s["rooms"].array[0];
                    copy["room"] = Value(double(r));
                    for (size_t i = 0; i < copy["spawns"].array.size(); ++i) copy["spawns"].array[i]["point"] = Value(double(10 * r + int(i)));
                    copy.object.erase("exits");
                    s["rooms"].array.push_back(copy);
                }
                s["joins"] = parse_json("[[0, 1], [0, 2], [0, 3]]");
                std::vector<Stage> stages;
                std::string said;
                return parse(m, stages, said) ? std::string() : said;
            };
            assert(joined(60).empty());  // 240 pots in the four rooms the hub loads
            const std::string said = joined(61);
            assert(said.find("room 0: ") != std::string::npos && said.find("(rooms 0, 1, 2, 3)") != std::string::npos && said.find("bodies 244 of 240") != std::string::npos);
            // a neighbour loads the hub and itself only (122 pots): the hub's is the refusal
            RoomActor stairs, flies, cloth;
            stairs.actor = "rising_stairs", flies.actor = "ambient", flies.variant = "fireflies", flies.decor.count = 12, cloth.actor = "decoration", cloth.variant = "tapestry";
            assert(shared_points(stairs) == 15 && shared_points(flies) == 12 && shared_points(cloth) == 4);
        }
        assert(!bad);
        // Check: the heat haze with another template than Dragon Roost's (its particle is in M_NewD2's bank)
        std::string text = room(at("v0", "heat_shimmer", ""));
        text.replace(text.find("M_NewD2"), 7, "Siren");
        bool template_warning = false;
        std::vector<uint8_t> none;
        for (const auto& pr : check(parse_json(text), [&](const std::string&) { return none; }))
            template_warning |= pr.severity == "warning" && pr.field == "rooms/0/actors/0" && pr.message.find("M_NewD2's particle bank") != std::string::npos;
        assert(template_warning);

        // sized push blocks: "scale" or "width_m" / "height_m", the table's tenths, the attribute record, the grab's
        // minimum height and Check's grid and collision rules
        assert(decor_variant("decoration", "mossy_block") && decor_variant("decoration", "mossy_block")->push &&
               std::string(decor_variant("decoration", "mossy_block")->name) == "Ecube");
        assert(decor_native("decoration", "mossy_block", {}, n, w) && n.params == 0x8C7FFF3Fu && n.tag == "ACTR" && n.angle_z == 0xFFFF);
        DecorFields stud;
        stud.scale = 110 / kPushBlockUnits, stud.scale_y = 55 / kPushBlockUnits;
        assert(decor_native("decoration", "mossy_block", stud, n, w) && n.tag == "SCOB" && n.scale[0] == 7 && n.scale[1] == 4 && n.scale[2] == 7);
        DecorFields half;
        half.scale = 0.5;
        assert(decor_native("decoration", "golden_box", half, n, w) && n.tag == "SCOB" && n.scale[0] == 5 && n.scale[1] == 5);
        assert(std::fabs(push_step_units(stud.scale) - 55) < 1e-9 && std::fabs(push_height_units(stud.scale, stud.scale_y) - 55) < 1e-9 &&
               std::fabs(push_width_units(stud.scale) - 110) < 1e-9 && push_height_units(0.5, 0) == 75);
        assert(kPushHeightMin * 100 > kGrabWallUnits);  // Link's lowest wall check must meet the block
        assert(push_sized(0.7333f, 0.3667f, 0.7333f) && !push_sized(1, 1, 1) && !push_sized(0.7f, 0.4f, 0.8f) && !push_sized(7.3f, 3.7f, 7.3f));
        {   // the attribute record: Osiblk's (type 1) words, sized for the stud
            uint8_t rec[kMoveboxAttrBytes] = {};
            auto put = [&](unsigned o, float v) { uint32_t u; std::memcpy(&u, &v, 4); rec[o] = uint8_t(u >> 24), rec[o + 1] = uint8_t(u >> 16), rec[o + 2] = uint8_t(u >> 8), rec[o + 3] = uint8_t(u); };
            auto get = [&](unsigned o) { const uint32_t u = uint32_t(rec[o]) << 24 | uint32_t(rec[o + 1]) << 16 | uint32_t(rec[o + 2]) << 8 | rec[o + 3]; float v; std::memcpy(&v, &u, 4); return v; };
            put(0x0C, 75), put(0x14, -5), put(0x64, 150), put(0x68, 150), put(0x6C, 0.007f), put(0x70, 150), put(0x74, 0.007f);
            rec[0x02] = 0, rec[0x03] = 4;  // the push moment count stays
            push_scale_attributes(rec, stud.scale, stud.scale_y);
            assert(std::fabs(get(0x0C) - 55) < 1e-3 && std::fabs(get(0x70) - 110) < 1e-3 && std::fabs(get(0x64) - 55) < 1e-3 && std::fabs(get(0x68) - 55) < 1e-3);
            assert(get(0x14) == -5 && rec[0x03] == 4 && std::fabs(get(0x74) - 0.007f * 150 / 110) < 1e-6 && std::fabs(get(0x6C) - 0.007f * 150 / 55) < 1e-6);
        }
        const std::string sized = at("stud", "decoration", "\"variant\": \"mossy_block\", \"width_m\": 1.1, \"height_m\": 0.55") + "," +
                                  at("cube", "decoration", "\"variant\": \"crate\", \"scale\": 0.6");
        assert(parse(parse_json(room(sized)), m, w));
        assert(std::fabs(m[0].rooms[0].actors[0].decor.scale - 110 / kPushBlockUnits) < 1e-9 && std::fabs(m[0].rooms[0].actors[0].decor.scale_y - 55 / kPushBlockUnits) < 1e-9);
        {
            const Value rs = recipe(m[0], "Zdeco000", {{"deco", "Zdeco000"}}, [](const std::string& p) { return p; });
            const auto& sa = rs.get("rooms").array[0].get("actors").array;
            assert(sa[0].get("name").string() == "Ecube" && sa[0].get("tag").string() == "SCOB" && sa[0].get("scale").array[0].number == 7 &&
                   sa[0].get("scale").array[1].number == 4 && sa[0].get("scale").array[2].number == 7);
            assert(sa[1].get("name").string() == "Kkiba" && sa[1].get("scale").array[1].number == 6);
        }
        bad += !refused(at("x", "decoration", "\"variant\": \"mossy_block\", \"height_m\": 0.3"), "0.35 to 3");
        bad += !refused(at("x", "decoration", "\"variant\": \"black_block\", \"width_m\": 3.5"), "0.6 to 3");
        bad += !refused(at("x", "decoration", "\"variant\": \"black_block\", \"width_m\": 1, \"scale\": 0.5"), "not both");
        bad += !refused(at("x", "decoration", "\"variant\": \"tapestry\", \"width_m\": 1"), "push block's");
        bad += !refused(at("x", "decoration", "\"variant\": \"tapestry\", \"height_m\": 1"), "snow or dust area's");
        bad += !refused(at("x", "pot", "\"width_m\": 1"), "push block's");
        bad += !refused(at("x", "pot", "\"height_m\": 1"), "field of an ambient effect");
        {   // what pots hold ("drops"): the item number in the low six bits, the rest of the word as it was
            std::vector<Stage> o;
            std::string w2, list;
            struct Case { const char *kind, *variant, *drops; uint32_t params; };
            const Case cases[] = {{"pot", "", "none", 0x707FFF3F}, {"pot", "", "random", 0x707FFF21}, {"big_pot", "", "supplies", 0x717FFF20}, {"pot", "", "heart", 0x707FFF00},
                                  {"pot", "", "rupee", 0x707FFF01}, {"pot", "", "magic", 0x707FFF09}, {"pot", "", "arrows", 0x707FFF10}, {"pot", "", "bombs", 0x707FFF0B},
                                  {"decoration", "water_jar", "random", 0x727FFF21}, {"decoration", "barrel", "random", 0x737FFF21}, {"decoration", "stool", "heart", 0x747FFF00},
                                  {"decoration", "skull", "random", 0x757FFF21}, {"decoration", "bucket", "random", 0x767FFF21}, {"decoration", "rock", "random", 0x707FFFE1},
                                  {"decoration", "crate", "random", 0x807FFF21}, {"decoration", "pillar", "random", 0x001FFFE1}, {"decoration", "pillar", "", 0x001FFFFF}};
            for (const auto& c : cases) {
                std::string more = *c.variant ? "\"variant\": \"" + std::string(c.variant) + "\"" : "";
                if (*c.drops) more += std::string(more.empty() ? "" : ", ") + "\"drops\": \"" + c.drops + "\"";
                list += std::string(list.empty() ? "" : ",") + at("d" + std::to_string(&c - cases), c.kind, more);
            }
            if (!parse(parse_json(room(list)), o, w2)) fprintf(stderr, "drops: %s\n", w2.c_str());
            assert(o.size() == 1);
            const Value rd = recipe(o[0], "Zdrops00", {{"deco", "Zdrops00"}}, [](const std::string& p) { return p; });
            const auto& a = rd.get("rooms").array[0].get("actors").array;
            assert(a.size() == std::size(cases));
            for (size_t i = 0; i < a.size(); ++i) {
                if (uint32_t(a[i].get("params").number) != cases[i].params) fprintf(stderr, "drops %zu: %08X\n", i, uint32_t(a[i].get("params").number)), ++bad;
            }
            for (const auto& d : kDecorVariants)  // every variant that can hold something is empty without the field
                if (can_hold(d.kind, d.variant)) assert((d.params & kDropMask) == 0x3F);
            bad += !refused(at("x", "pot", "\"drops\": \"fairy\""), "\"drops\" is none, random, supplies, heart");
            bad += !refused(at("x", "pot", "\"drops\": 1"), "\"drops\" is none, random");
            bad += !refused(at("x", "bokoblin", "\"drops\": \"random\""), "is for a pot, a big_pot or a decoration that breaks");
            bad += !refused(at("x", "decoration", "\"variant\": \"mossy_block\", \"drops\": \"random\""), "a decoration that breaks (water_jar, barrel");
            bad += !refused(at("x", "shutter", "\"drops\": \"random\""), "is for a pot");
        }
        assert(!bad);
        {   // Check: a 3x plate on the stud's grid (5 pushes of 55 cm) and one off it; the grid path through a wall; a stud
            // inside a wall; one boxed in; one over nothing
            auto stage_with = [&](const std::string& actors) {
                std::vector<Stage> st;
                std::string why2;
                if (!parse(parse_json(room(actors)), st, why2)) fprintf(stderr, "push check: %s\n", why2.c_str());
                assert(st.size() == 1);
                return st[0];
            };
            auto stud_at = [&](const std::string& id, double x, double z) {
                return "{\"id\": \"" + id + "\", \"actor\": \"decoration\", \"variant\": \"mossy_block\", \"width_m\": 1.1, \"height_m\": 0.55, \"position\": {\"x\": " +
                       std::to_string(x) + ", \"y\": 0, \"z\": " + std::to_string(z) + "}}";
            };
            auto plate_at = [&](const std::string& id, double x, double z, int scale = 3) {
                return "{\"id\": \"" + id + "\", \"actor\": \"floor_switch\", \"sets\": \"" + id + "-on\", \"scale\": " + std::to_string(scale) + ", \"position\": {\"x\": " + std::to_string(x) +
                       ", \"y\": 0, \"z\": " + std::to_string(z) + "}}";
            };
            auto has = [](const std::vector<Problem>& ps, const std::string& part) {
                for (const auto& p : ps)
                    if (p.message.find(part) != std::string::npos) return true;
                return false;
            };
            // the room: a floor 40 x 40 m and a wall across x = 2000 (z -2000..2000, 0..3 m)
            GlbCollision col;
            col.vertices = {{-2000, 0, -2000}, {2000, 0, -2000}, {2000, 0, 2000}, {-2000, 0, 2000}, {600, 0, -2000}, {600, 0, 2000}, {600, 300, 2000}, {600, 300, -2000}};
            col.triangles = {{0, 2, 1}, {0, 3, 2}, {4, 5, 6}, {4, 6, 7}};
            col.surfaces.assign(col.triangles.size(), "floor");
            std::vector<Problem> ps;
            // a 3x plate counts a block within 90 cm of its middle: anywhere on a 55 cm grid; a plate of scale 1 within 30 cm
            Stage st = stage_with(stud_at("a", 0, 0) + "," + plate_at("on", 0, 275) + "," + plate_at("big", 27, 302) + "," + plate_at("off", 27, 302, 1));
            push_block_problems(st, st.rooms[0], 0, &col, ps);
            assert(!has(ps, "floor switch on ") && !has(ps, "floor switch big ") && has(ps, "floor switch off is off every push block's grid") &&
                   !has(ps, "doesn't fit") && !has(ps, "can't move"));
            ps.clear();
            st = stage_with(stud_at("b", 300, 0) + "," + plate_at("distant", 300 + 8 * 55, 0));  // 8 pushes along x, through the wall at x 600
            push_block_problems(st, st.rooms[0], 0, &col, ps);
            assert(has(ps, "push block b: its grid reaches floor switch distant") && !has(ps, "off every push block's grid"));
            ps.clear();
            st = stage_with(stud_at("c", 600, 0));  // the wall runs through it
            push_block_problems(st, st.rooms[0], 0, &col, ps);
            assert(has(ps, "push block c (1.10 m wide, 0.55 m high) doesn't fit"));
            ps.clear();
            st = stage_with(stud_at("d", 0, 3000));  // past the floor's edge
            push_block_problems(st, st.rooms[0], 0, &col, ps);
            assert(has(ps, "push block d has no floor under it"));
            ps.clear();
            GlbCollision box = col;  // four walls 40 cm from each side of a stud at the origin
            for (const auto& [x0, z0, x1, z1] : std::vector<std::array<double, 4>>{{-95, -95, 95, -95}, {95, -95, 95, 95}, {95, 95, -95, 95}, {-95, 95, -95, -95}}) {
                const uint32_t b0 = uint32_t(box.vertices.size());
                box.vertices.push_back({x0, 0, z0}), box.vertices.push_back({x1, 0, z1}), box.vertices.push_back({x1, 300, z1}), box.vertices.push_back({x0, 300, z0});
                box.triangles.push_back({b0, b0 + 1, b0 + 2}), box.triangles.push_back({b0, b0 + 2, b0 + 3});
                box.surfaces.push_back("wall"), box.surfaces.push_back("wall");
            }
            st = stage_with(stud_at("e", 0, 0));
            push_block_problems(st, st.rooms[0], 0, &box, ps);
            assert(has(ps, "push block e can't move"));
            ps.clear();
            push_block_problems(st, st.rooms[0], 0, nullptr, ps);  // without the collision: the grid rules only
            assert(ps.empty());
        }
    }
    // the enemies of the Rime Observatory (dungeon-design DESIGN-v3 section 6): the Armos, the Peahat and the Wizzrobe as
    // the decomp reads their words, and the three variants a guest mod makes (the game sees the base variant)
    {
        NativeActor n;
        std::string w;
        assert(native_actor("armos", "", "", 0, n, w) && n.name == "amos2" && n.params == 0xFF00FF00u && n.tag == "ACTR");  // SDK v3's proven word
        PuzzleFields f;
        f.wake_radius = 9.4;
        f.wakes_on.number = 12, f.wakes_on.value = 12;
        assert(native_actor("armos", "", "", 0, n, w, 0, 0, &f) && n.params == 0x0C010900u);  // sleeps until switch 12, wakes within 9 m
        assert(!native_actor("armos", "knight", "", 0, n, w) && w.find("no variants") != std::string::npos);
        assert(native_actor("peahat", "", "", 0, n, w) && n.name == "p_hat" && n.params == 0xFFFFFF00u);
        assert(native_actor("peahat", "star_gyre", "", 0, n, w) && n.params == 0x47FFFF00u && (n.params >> 24) == kStarGyreMarker);
        PuzzleFields ph;
        ph.notice = 12, ph.notice_height = 3;
        assert(native_actor("peahat", "peahat", "", 0, n, w, 0, 0, &ph) && n.params == 0xFF030C00u);
        assert(!native_actor("peahat", "seahat", "", 0, n, w) && w.find("star_gyre") != std::string::npos);  // not over a mod stage's floor
        assert(native_actor("wizzrobe", "", "", 0, n, w) && n.name == "wiz_r" && n.params == 0xFFFFFF00u && n.path.empty());
        assert(native_actor("wizzrobe", "astromancer", "", 0, n, w) && n.params == 0xFFFFFF00u);
        assert(!native_actor("wizzrobe", "summoner_keese", "", 0, n, w) && w.find("astromancer") != std::string::npos);
        PuzzleFields wz;
        wz.appears_on.name = "rime-awake", wz.appears_on.value = 42;
        wz.path = {{100, 0, 0}, {0, 0, 100}};
        assert(native_actor("wizzrobe", "astromancer", "", 0, n, w, 0, 0, &wz) && n.params == 0xFF2AFF00u && n.path.size() == 2 && n.path_byte == 3);
        assert(native_actor("chuchu", "rime", "", 0, n, w) && n.name == "c_green" && n.params == 0xFF000000u);
        assert(native_actor("chuchu", "red", "", 0, n, w) && n.name == "c_red");
        assert(!native_actor("chuchu", "frost", "", 0, n, w) && w.find("rime") != std::string::npos && w.find("yellow") != std::string::npos);
        assert(native_actor("bokoblin", "machete", "", 0, n, w) && n.params == 0xFFFFFF44u && native_actor("keese", "fire", "", 0, n, w) && n.name == "Fkeeth");
        assert(n.path.empty() && native_actor("bokoblin", "", "", 0, n, w) && n.params == 0xFFFFFF04u && n.path.empty());  // without a path: stands (type 4)
        PuzzleFields bk;  // a patrol (the Forsaken Fortress's guards: sight 5.5 m, a room path in byte 2): type 0, the path's number given by the builder
        bk.path = {{0, 0, 0}, {600, 0, 0}, {600, 0, 600}}, bk.path_closed = true, bk.sight = 5.5;
        assert(native_actor("bokoblin", "shield", "", 0, n, w, 0, 0, &bk) && n.name == "Bk" && n.params == 0xFFFF3720u && n.path.size() == 3 && n.path_byte == 2 && n.path_loop);
        bk.path_closed = false, bk.sight = 0;
        assert(native_actor("bokoblin", "", "", 0, n, w, 0, 0, &bk) && n.params == 0xFFFFFF00u && !n.path_loop);
        // its patrol notices Link at its own sight only with "sight_m" (the game's patrols keep l_bkHIO's 10 m); the byte
        // gives tens of units: 15 m is byte 150, 1500 units
        RoomActor guard;
        guard.actor = "bokoblin", guard.puzzle.path = {{0, 0, 0}, {600, 0, 0}};
        assert(!patrol_sight(guard));
        guard.puzzle.sight = 15;
        assert(patrol_sight(guard) && native_actor("bokoblin", "", "", 0, n, w, 0, 0, &guard.puzzle) && sight_distance(uint8_t(n.params >> 8)) == 1500.f);
        RoomActor standing = guard;
        standing.puzzle.path.clear();  // a standing one: the game uses its sight byte itself
        RoomActor other = guard;
        other.actor = "darknut";
        assert(!patrol_sight(standing) && !patrol_sight(other) && sight_distance(0xFF) == 0.f && sight_distance(55) == 550.f);
        // the Forsaken Fortress's searchlight: the switch it sets when it finds Link in angle x's high byte (required: without
        // it the actor would order the fortress's events), kind a switch never set (or the one that stops it), its room path
        PuzzleFields sl;
        assert(!native_actor("searchlight", "", "", 0, n, w, 0, 0, &sl) && w.find("\"sets\"") != std::string::npos);
        sl.sets.name = "seen", sl.sets.value = 5;
        assert(native_actor("searchlight", "", "", 0, n, w, 0, 0, &sl) && n.name == "Search" && n.params == 0xBFFFFFFFu && n.angle_x == 0x05FF && n.path.empty());
        sl.path = {{0, 0, 0}, {800, 0, 0}, {800, 0, 800}}, sl.path_closed = true, sl.stops_on.name = "lights-out", sl.stops_on.value = 7;
        assert(native_actor("searchlight", "", "", 0, n, w, 0, 0, &sl) && n.params == 0x07FFFFFFu && n.path.size() == 3 && n.path_byte == 2 && n.path_loop);
        assert(!native_actor("searchlight", "wide", "", 0, n, w, 0, 0, &sl));
        // with "caught" instead it catches Link as in the fortress: no switch in angle x (0xFFFF, the game's catch); one of the two
        sl.caught = true;
        assert(!native_actor("searchlight", "", "", 0, n, w, 0, 0, &sl) && w.find("one of") != std::string::npos);
        sl.sets = SwitchRef{};
        assert(native_actor("searchlight", "", "", 0, n, w, 0, 0, &sl) && n.angle_x == 0xFFFF && n.params == 0x07FFFFFFu);
        assert(variant_tag("chuchu", "") == "green" && variant_tag("chuchu", "rime") == "rime" && variant_tag("armos", "") == "armos" && variant_tag("wizzrobe", "") == "red");
        assert(stage_enemy("armos") && stage_enemy("peahat") && stage_enemy("wizzrobe") && !stage_enemy("pot"));

        // in a manifest: the fields, their kinds and ranges; the switches they name; the recipe's words and path
        const std::string m = R"({"stages": [{"id": "rime", "template": "Siren", "entrance": {"stage": "sea", "room": 44, "point": 0},
          "rooms": [{"room": 0, "ground": "a.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}],
            "actors": [
              {"id": "am1", "actor": "armos", "position": {"x": 300, "y": 0, "z": 0}, "wake_radius": 8, "wakes_on_switch": "r8-wake"},
              {"id": "gy1", "actor": "peahat", "variant": "star_gyre", "position": {"x": 0, "y": 400, "z": 500}, "leash_m": 6, "appears_on_switch": "rime-awake"},
              {"id": "wz1", "actor": "wizzrobe", "variant": "astromancer", "position": {"x": -500, "y": 0, "z": 0},
               "path": [{"x": -500, "y": 0, "z": 0}, {"x": -800, "y": 200, "z": 300}, {"x": -200, "y": 0, "z": 300}]},
              {"id": "chu1", "actor": "chuchu", "variant": "rime", "position": {"x": 0, "y": 0, "z": -500}},
              {"id": "c1", "actor": "crystal_switch", "sets": "rime-awake", "position": {"x": 0, "y": 0, "z": 900}},
              {"id": "c2", "actor": "crystal_switch", "sets": "r8-wake", "position": {"x": 0, "y": 0, "z": 990}},
              {"id": "bk1", "actor": "bokoblin", "variant": "machete", "position": {"x": 0, "y": 0, "z": 300}, "sight_m": 8, "path_closed": true,
               "path": [{"x": 0, "y": 0, "z": 300}, {"x": 700, "y": 0, "z": 300}, {"x": 700, "y": 0, "z": 900}]},
              {"id": "sl1", "actor": "searchlight", "position": {"x": 0, "y": 2600, "z": 0}, "sets": "r8-wake", "path_closed": true,
               "path": [{"x": 1000, "y": 0, "z": 0}, {"x": 0, "y": 0, "z": 1000}, {"x": -1000, "y": 0, "z": 0}]}]}],
          "doors": [{"position": {"x": 0, "y": 0, "z": 1500}, "rooms": [0], "lock": "sealed"}],
          "warps": [{"id": "w1", "room": 0, "position": {"x": 0, "y": 0, "z": 0}, "size": {"x": 100, "y": 100, "z": 100}}]}]})";
        std::vector<Stage> st;
        assert(parse(parse_json(m), st, w));
        const Stage& s = st[0];
        const unsigned awake = s.switches.at("rime-awake"), wake = s.switches.at("r8-wake");
        const Value r = recipe(s, "Zabcdef", {}, [](const std::string& p) { return "/x/" + p; });
        const auto& acts = r.get("rooms").array[0].get("actors").array;
        assert(acts[0].get("name").string() == "amos2" && uint32_t(acts[0].get("params").number) == (wake << 24 | 0x00010800u));
        assert(uint32_t(acts[1].get("params").number) == 0x47FFFF00u);  // the leash and the switch are the guest mod's (the tag), not the game's
        assert(uint32_t(acts[2].get("params").number) == 0xFFFFFF00u && acts[2].get("path_byte").number == 3 && acts[2].get("path").array.size() == 3);
        assert(acts[2].get("path").array[1].array[0].number == -800 && acts[2].get("path").array[1].array[1].number == 200);  // the points as given
        assert(acts[3].get("name").string() == "c_green");
        assert(acts[6].get("name").string() == "Bk" && uint32_t(acts[6].get("params").number) == 0xFFFF5040u && acts[6].get("path_byte").number == 2 &&
               acts[6].get("path_loop").boolean && acts[6].get("path").array.size() == 3 && acts[6].get("path").array[1].array[0].number == 700);
        assert(acts[2].get("path_loop").type == Value::Null);  // the Wizzrobe's path stays open
        assert(acts[7].get("name").string() == "Search" && uint32_t(acts[7].get("params").number) == 0xBFFFFFFFu && acts[7].get("path_byte").number == 2 &&
               acts[7].get("path_loop").boolean && uint32_t(acts[7].get("angle_x").number) == (wake << 8 | 0xFFu));  // finding Link sets r8-wake
        // the guest mods' tag finds a placed actor by its room and place
        const RoomActor* found = placed_actor(s, 0, 0.5, 400, 499.2);
        assert(found && found->id == "gy1" && found->puzzle.leash == 6 && found->puzzle.appears_on.value == awake);
        assert(!placed_actor(s, 0, 0, 400, 520) && !placed_actor(s, 1, 0, 400, 500));
        {  // an enemy standing on a floor switch at the same place (found in the game: an Armos on its plate) is the enemy
            Stage two = s;
            RoomActor plate;
            plate.id = "under", plate.actor = "floor_switch", plate.position = two.rooms[0].actors[0].position;
            two.rooms[0].actors.insert(two.rooms[0].actors.begin(), plate);
            const RoomActor* on = placed_actor(two, 0, 300, 0, 0);
            assert(on && on->id == "am1");
        }
        // the game's own switches: the sealed door's
        const auto gs = game_switches(s);
        assert(gs.size() == 1 && gs[0].number == kNeverSwitch && gs[0].owner == "doors/0" && gs[0].what.find("sealed") != std::string::npos);
        // the fields' rules
        auto refused = [&](const std::string& from, const std::string& to, const std::string& part) {
            std::string t = m;
            const size_t at = t.find(from);
            assert(at != std::string::npos);
            t.replace(at, from.size(), to);
            std::vector<Stage> o;
            std::string why;
            const bool ok = parse(parse_json(t), o, why);
            if (ok || why.find(part) == std::string::npos) fprintf(stderr, "expected \"%s\" for %s, got %s\n", part.c_str(), to.c_str(), ok ? "success" : why.c_str());
            return !ok && why.find(part) != std::string::npos;
        };
        assert(refused("\"wake_radius\": 8", "\"wake_radius\": 30", "\"wake_radius\" is 1 to 25"));
        assert(refused("\"variant\": \"star_gyre\", ", "", "a star_gyre's"));  // a plain peahat has no leash
        assert(refused("\"wake_radius\": 8", "\"notice_m\": 8", "\"notice_m\" is not a field of a armos"));
        assert(refused("{\"x\": -800, \"y\": 200, \"z\": 300}, {\"x\": -200, \"y\": 0, \"z\": 300}", "{\"x\": -800}", "2 to 16 points"));
        assert(refused("\"id\": \"am1\"", "\"id\": \"Am1\"", "actor id \"Am1\": lowercase letters, digits, - _ . (1 to 32); uppercase letters aren't allowed (\"am1\" is)"));
        assert(refused("\"id\": \"w1\"", "\"id\": \"W2\"", "a warp id \"W2\": lowercase letters"));
        assert(refused("\"id\": \"rime\"", "\"id\": \"Rime\"", "a stage id \"Rime\""));
        assert(refused("\"leash_m\": 6", "\"leash\": 6", "actor gy1: unknown field \"leash\""));
        assert(refused("\"wakes_on_switch\": \"r8-wake\"", "\"wakes_on_switch\": \"R8\"", "\"wakes_on_switch\" is a switch"));
        assert(refused("\"sight_m\": 8, \"path_closed\": true,", "\"sight_m\": 30,", "\"sight_m\" is 1 to 25"));
        assert(refused("\"sets\": \"r8-wake\", \"path_closed\"", "\"path_closed\"", "a searchlight needs one of \"sets\""));
        assert(refused("\"sets\": \"r8-wake\", \"path_closed\"", "\"sets\": \"r8-wake\", \"caught\": {\"room\": 0, \"point\": 0}, \"path_closed\"",
                       "a searchlight needs one of"));
        assert(refused("\"sets\": \"r8-wake\", \"path_closed\"", "\"caught\": {\"room\": 0, \"point\": 3}, \"path_closed\"", "searchlight sl1 sends Link to a spawn"));
        assert(refused("\"sets\": \"r8-wake\", \"path_closed\"", "\"caught\": {\"room\": 0}, \"path_closed\"", "\"caught\" is a place"));
        assert(refused("\"wake_radius\": 8,", "\"wake_radius\": 8, \"caught\": {\"room\": 0, \"point\": 0},", "\"caught\" is a searchlight's"));
        {  // a catching searchlight: the fortress's three catch events go into the stage's event list (the builder writes Nintendo's shape)
            std::string t = m;
            const std::string from = "\"sets\": \"r8-wake\", \"path_closed\"";
            t.replace(t.find(from), from.size(), "\"caught\": {\"room\": 0, \"point\": 0}, \"path_closed\"");
            std::vector<Stage> o;
            std::string why;
            assert(parse(parse_json(t), o, why));
            const RoomActor& lamp = o[0].rooms[0].actors[7];
            assert(lamp.puzzle.caught && lamp.caught.own && lamp.caught.stage.empty() && lamp.caught.room == 0 && lamp.caught.point == 0);
            const Value rc = recipe(o[0], "Zabcdef", {}, [](const std::string& p) { return "/x/" + p; });
            assert(uint32_t(rc.get("rooms").array[0].get("actors").array[7].get("angle_x").number) == 0xFFFFu);
            std::vector<std::string> names;
            for (const auto& e : rc.get("events").array)
                if (e.get("search").type == Value::String) names.push_back(e.get("name").string() + "/" + e.get("search").string());
            assert((names == std::vector<std::string>{"Search_Light_Find/find", "Search_Light_Find_With_Barrel/barrel", "Search_Light_Find_Wall/wall"}));
            // a lamp that sets a switch orders none of them
            const Value rs = recipe(s, "Zabcdef", {}, [](const std::string& p) { return "/x/" + p; });
            for (const auto& e : rs.get("events").array) assert(e.get("search").type == Value::Null);
        }
        assert(refused("\"id\": \"sl1\", \"actor\": \"searchlight\",", "\"id\": \"sl1\", \"actor\": \"searchlight\", \"sight_m\": 4,", "\"sight_m\" is not a field of a searchlight"));
        assert(refused("\"variant\": \"rime\", \"position\"", "\"variant\": \"rime\", \"sight_m\": 4, \"position\"", "\"sight_m\" is not a field of a chuchu"));
        {  // a closed path needs the path
            std::string t = m;
            const size_t a = t.find(",\n               \"path\": [{\"x\": 0, \"y\": 0, \"z\": 300}");
            assert(a != std::string::npos);
            t.erase(a, t.find("]}]}],", a) + 1 - a);
            std::vector<Stage> o;
            std::string why;
            assert(!parse(parse_json(t), o, why) && why.find("\"path_closed\" closes a \"path\"") != std::string::npos);
        }
        // Check counts the new enemies for an enemies door, and the editor's list of switches the game sets
        const std::string door = R"({"stages": [{"id": "g", "template": "Siren", "entrance": {"stage": "sea", "room": 44, "point": 0},
          "rooms": [{"room": 0, "ground": "a.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}],
                     "actors": [{"id": "am", "actor": "armos", "position": {"x": 0, "y": 0, "z": 0}},
                                {"id": "key", "actor": "chest", "item": "small_key", "appears_when_enemies_dead": true, "position": {"x": 0, "y": 0, "z": 50}}]},
                    {"room": 1, "ground": "a.glb", "spawns": [{"point": 1, "position": {"x": 0, "y": 0, "z": 0}}]},
                    {"room": 2, "ground": "a.glb", "spawns": [{"point": 2, "position": {"x": 0, "y": 0, "z": 0}}]}],
          "doors": [{"position": {"x": 0, "y": 0, "z": 0}, "rooms": [0, 1], "lock": "enemies"},
                    {"position": {"x": 0, "y": 0, "z": 0}, "rooms": [1, 2], "lock": "small_key"}]}]})";
        const std::vector<uint8_t> none;
        for (const auto& pr : check(parse_json(door), [&](const std::string&) { return none; }))
            assert(pr.message.find("has none") == std::string::npos);  // the Armos is the room's enemy
        std::vector<Stage> gst;
        assert(parse(parse_json(door), gst, w));
        const auto gsw = game_switches(gst[0]);
        assert(gsw.size() == 3 && gsw[0].number == 127 && gsw[0].what.find("small-key") != std::string::npos);
        assert(gsw[1].number == 126 && gsw[1].what.find("enemies door") != std::string::npos && gsw[2].number == 125 && gsw[2].owner == "rooms/0/actors/1");
    }
    // one-sided collision walls Link can reach from behind (Check's warning): a floor and walls as a GLB with its data
    {
        auto glb = [](const std::vector<float>& pos, const std::vector<uint32_t>& idx, const char* material = "col_stone") {
            std::vector<uint8_t> bin;
            auto put = [&](uint32_t v) { for (int k = 0; k < 4; ++k) bin.push_back(uint8_t(v >> (8 * k))); };
            for (float f : pos) { uint32_t u; std::memcpy(&u, &f, 4); put(u); }
            for (uint32_t i : idx) put(i);
            char json[1024];
            std::snprintf(json, sizeof json,
                          R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0,"name":"room_col"}],"meshes":[{"name":"room_col","primitives":[{"attributes":{"POSITION":0},"indices":1,"material":0}]}],"materials":[{"name":"%s"}],"buffers":[{"byteLength":%zu}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":%zu},{"buffer":0,"byteOffset":%zu,"byteLength":%zu}],"accessors":[{"bufferView":0,"componentType":5126,"count":%zu,"type":"VEC3"},{"bufferView":1,"componentType":5125,"count":%zu,"type":"SCALAR"}]})",
                          material, bin.size(), pos.size() * 4, pos.size() * 4, idx.size() * 4, pos.size() / 3, idx.size());
            std::string j = json;
            while (j.size() % 4) j += ' ';
            std::vector<uint8_t> b = {'g', 'l', 'T', 'F', 2, 0, 0, 0, 0, 0, 0, 0};
            auto put32 = [&](uint32_t v) { for (int k = 0; k < 4; ++k) b.push_back(uint8_t(v >> (8 * k))); };
            put32(uint32_t(j.size()));
            for (char c : std::string("JSON")) b.push_back(uint8_t(c));
            b.insert(b.end(), j.begin(), j.end());
            put32(uint32_t(bin.size()));
            b.insert(b.end(), {'B', 'I', 'N', 0});
            b.insert(b.end(), bin.begin(), bin.end());
            const uint32_t total = uint32_t(b.size());
            for (int k = 0; k < 4; ++k) b[8 + k] = uint8_t(total >> (8 * k));
            return b;
        };
        // a floor 10 x 10 m (metres, y up), faces up
        std::vector<float> pos = {-5, 0, -5, 5, 0, -5, 5, 0, 5, -5, 0, 5};
        std::vector<uint32_t> floor = {0, 2, 1, 0, 3, 2};
        // a 1 m parapet at z = 0 facing +z, one face: the floor goes on behind it
        auto add_quad = [&](std::vector<float>& p, std::vector<uint32_t>& t, float x0, float x1, float y0, float y1, float z, bool towards_plus) {
            const uint32_t b = uint32_t(p.size() / 3);
            p.insert(p.end(), {x0, y0, z, x1, y0, z, x1, y1, z, x0, y1, z});
            if (towards_plus) t.insert(t.end(), {b, b + 1, b + 2, b, b + 2, b + 3});
            else t.insert(t.end(), {b, b + 2, b + 1, b, b + 3, b + 2});
        };
        GlbCollision c;
        {
            auto p = pos;
            auto t = floor;
            add_quad(p, t, -2, 2, 0, 1, 0, true);
            assert(glb_collision(glb(p, t), c) && c.triangles.size() == 4 && c.surfaces[0] == "col_stone");
            assert(std::fabs(c.vertices[1][0] - 500) < 1e-3);  // metres x 100
            const auto flagged = one_sided_walls(c);
            assert(flagged.size() == 2 && std::fabs(flagged[0][2]) < 1);
            // in Check: a warning on the room's ground
            const std::string one = R"({"stages": [{"id": "p", "template": "Siren", "entrance": {"stage": "sea", "room": 44, "point": 0},
              "rooms": [{"room": 0, "ground": "a.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}]}]}]})";
            bool warned = false;
            const auto bytes = glb(p, t);
            for (const auto& pr : check(parse_json(one), [&](const std::string&) { return bytes; }))
                warned |= pr.severity == "warning" && pr.message.find("one-sided") != std::string::npos && pr.message.find("Solidify") != std::string::npos;
            assert(warned);
            // its back face added: no warning
            add_quad(p, t, -2, 2, 0, 1, -0.05f, false);
            assert(glb_collision(glb(p, t), c) && one_sided_walls(c).empty());
        }
        {  // a closed box (a pillar) on the floor, and a stair's riser with its tread: no warning
            auto p = pos;
            auto t = floor;
            add_quad(p, t, -1, 1, 0, 2, 1, true);    // the box's front (+z)
            add_quad(p, t, -1, 1, 0, 2, -1, false);  // its back (-z)
            const uint32_t b = uint32_t(p.size() / 3);
            p.insert(p.end(), {1, 0, -1, 1, 0, 1, 1, 2, 1, 1, 2, -1, -1, 0, -1, -1, 0, 1, -1, 2, 1, -1, 2, -1});
            t.insert(t.end(), {b, b + 2, b + 1, b, b + 3, b + 2, b + 4, b + 5, b + 6, b + 4, b + 6, b + 7});  // +x and -x sides
            add_quad(p, t, 3, 4.5f, 0, 0.25f, 3, true);  // a riser facing +z at z = 3, 25 cm
            const uint32_t q = uint32_t(p.size() / 3);
            p.insert(p.end(), {3, 0.25f, 3, 4.5f, 0.25f, 3, 4.5f, 0.25f, 2, 3, 0.25f, 2});
            t.insert(t.end(), {q, q + 1, q + 2, q, q + 2, q + 3});  // its tread (faces up)
            assert(glb_collision(glb(p, t), c));
            const auto flagged = one_sided_walls(c);
            if (!flagged.empty()) fprintf(stderr, "unexpected one-sided wall at %g %g %g\n", flagged[0][0], flagged[0][1], flagged[0][2]);
            assert(flagged.empty());
        }
        {  // a wall over water: nothing to walk on behind it (water is not a floor)
            auto p = pos;
            auto t = floor;
            add_quad(p, t, -2, 2, 0, 1, 0, true);
            assert(glb_collision(glb(p, t, "col_water"), c) && one_sided_walls(c).empty());
        }
        {  // a door's passage (Check's warning): a post 30 cm in front of a door at z = 0 facing +z stops the door's scene
            auto post = [&](float x, float z, float r) {  // a closed square post, 3 m high
                auto p = pos;
                auto t = floor;
                add_quad(p, t, x - r, x + r, 0, 3, z + r, true);
                add_quad(p, t, x - r, x + r, 0, 3, z - r, false);
                const uint32_t b = uint32_t(p.size() / 3);
                p.insert(p.end(), {x + r, 0, z - r, x + r, 0, z + r, x + r, 3, z + r, x + r, 3, z - r, x - r, 0, z - r, x - r, 0, z + r, x - r, 3, z + r, x - r, 3, z - r});
                t.insert(t.end(), {b, b + 2, b + 1, b, b + 3, b + 2, b + 4, b + 5, b + 6, b + 4, b + 6, b + 7});
                return glb(p, t);
            };
            const Point door{0, 0, 0};
            auto blocks = [&](const std::vector<uint8_t>& bytes, double angle) {
                assert(glb_collision(bytes, c));
                return door_passage_blocks(c, door, angle).size();
            };
            const auto in_way = post(0.2f, -0.6f, 0.3f);  // the Rime Observatory's D5: its centre 0.6 m behind the door, 20 cm aside
            assert(blocks(in_way, 0) > 0);
            const auto aside = post(0.2f, -1.4f, 0.3f);
            assert(blocks(aside, 0) > 0 && blocks(aside, 90) == 0);  // a door facing +x: the post stands beside its passage
            assert(blocks(post(1.2f, -0.6f, 0.3f), 0) == 0);  // by the doorway's edge (the jamb's place)
            assert(blocks(post(0, -2.6f, 0.3f), 0) == 0);     // 2.3 m and more from the door
            assert(blocks(glb(pos, floor), 0) == 0);          // the floor alone
            // in Check: a warning on the door, naming the room whose ground has it
            const std::string two = R"({"stages": [{"id": "p", "template": "Siren", "kind": "dungeon", "entrance": {"stage": "sea", "room": 44, "point": 0},
              "rooms": [{"room": 0, "ground": "a.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 300}}]},
                        {"room": 1, "ground": "b.glb", "spawns": [{"point": 1, "position": {"x": 0, "y": 0, "z": -300}}]}],
              "doors": [{"position": {"x": 0, "y": 0, "z": 0}, "angle": 0, "rooms": [0, 1]}]}]})";
            const auto clear = glb(pos, floor);
            bool warned = false;
            for (const auto& pr : check(parse_json(two), [&](const std::string& path) { return path == "b.glb" ? in_way : clear; }))
                warned |= pr.severity == "warning" && pr.field == "doors/0" && pr.message.find("room 1's ground in its passage") != std::string::npos &&
                          pr.message.find("never ends") != std::string::npos;
            assert(warned);
            for (const auto& pr : check(parse_json(two), [&](const std::string&) { return clear; })) assert(pr.message.find("passage") == std::string::npos);
        }
        assert(!glb_collision(std::vector<uint8_t>{'g', 'l', 'T', 'F'}, c));
    }
    // memory: a hub whose room table row loads nine rooms with two 1024 x 1024 texture overrides each is over the room
    // archive budget (a warning on the hub only); with 256 x 256 overrides it fits
    {
        assert(override_bytes(768, 1024) == 3145728 + 1408768 + 0x4000);  // stage_builder.py: base level and mip chain
        assert(override_bytes(64, 8) == 2048 + 2560 + 0x4000);
        auto stage = [](unsigned rooms) {
            std::string t = R"({"stages": [{"id": "hub", "template": "Cave01", "entrance": {"stage": "sea", "room": 34, "point": 1}, "rooms": [)";
            for (unsigned k = 0; k < rooms; ++k)
                t += std::string(k ? ", " : "") + "{\"room\": " + std::to_string(k) + ", \"ground\": \"g.glb\", \"textures\": {\"Txy_koori8\": \"a.png\", \"Txy_koori6\": \"b.png\"}, " +
                     "\"spawns\": [{\"point\": " + std::to_string(k) + ", \"position\": {\"x\": 0, \"y\": 0, \"z\": 0}}]}";
            t += R"(], "doors": [)";
            for (unsigned k = 1; k < rooms; ++k)
                t += std::string(k > 1 ? ", " : "") + "{\"position\": {\"x\": " + std::to_string(100 * k) + ", \"y\": 0, \"z\": 0}, \"angle\": 0, \"rooms\": [0, " + std::to_string(k) + "]}";
            return t + "]}]}";
        };
        auto png = [](uint32_t w, uint32_t h) {
            std::vector<uint8_t> b = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R'};
            for (uint32_t v : {w, h})
                for (int k = 3; k >= 0; --k) b.push_back(uint8_t(v >> (8 * k)));
            b.insert(b.end(), {8, 6, 0, 0, 0, 0, 0, 0, 0});
            return b;
        };
        for (uint32_t side : {1024u, 256u}) {
            std::vector<Stage> m;
            assert(parse(parse_json(stage(10)), m, why));
            assert((loaded_rooms(m[0], 0) == std::vector<unsigned>{0, 1, 2, 3, 4, 5, 6, 7, 8, 9}) && (loaded_rooms(m[0], 4) == std::vector<unsigned>{0, 4}));
            unsigned hub = 0, others = 0;
            for (const auto& pr : check(parse_json(stage(10)), [&](const std::string& p) { return p == "g.glb" ? std::vector<uint8_t>{} : png(side, side); }))
                if (pr.severity == "warning" && pr.message.find("MiB (estimated)") != std::string::npos) (pr.field == "rooms/0" ? hub : others)++;
            if (hub != (side == 1024u) || others) fprintf(stderr, "memory warnings: hub %u others %u (side %u)\n", hub, others, side);
            assert(hub == (side == 1024u) && !others);
        }
        // the same rooms with their 1024 x 1024 pictures packed are far below the budget, with transparent parts too
        {
            std::string t = stage(10);
            for (size_t at = 0; (at = t.find("\"textures\"", at)) != std::string::npos; at += 40) t.replace(at, 0, "\"packed_textures\": true, ");
            for (const bool alpha : {false, true})
                for (const auto& pr : check(parse_json(t), [&](const std::string& p) { return p == "g.glb" ? std::vector<uint8_t>{} : png(1024, 1024); }, {}, [&](const std::vector<uint8_t>&) { return alpha; }))
                    assert(pr.message.find("MiB (estimated)") == std::string::npos);
            assert(packed_bytes(1024, 1024, false) == 701440 + 0x4000 && packed_bytes(512, 512, false) == 177152 + 0x4000);
        }
        // the extra materials' pictures count as overrides do: two 1024 x 1024 pictures per room are over the budget;
        // the same picture shared by both extra materials of each room is stored (and counted) once and fits
        for (bool shared : {false, true}) {
            std::string t = stage(10);
            const std::string from = "\"textures\": {\"Txy_koori8\": \"a.png\", \"Txy_koori6\": \"b.png\"}";
            const std::string to = std::string("\"extra_materials\": {\"lower\": {\"from\": \"wall_v\", \"textures\": {\"Txy_koori6\": \"a.png\"}}, ") +
                                   "\"border\": {\"from\": \"floor_v\", \"textures\": {\"Txy_koori8\": \"" + (shared ? "a" : "b") + ".png\"}}}";
            for (size_t at; (at = t.find(from)) != std::string::npos;) t.replace(at, from.size(), to);
            unsigned hub = 0;
            for (const auto& pr : check(parse_json(t), [&](const std::string& p) { return p == "g.glb" ? std::vector<uint8_t>{} : png(1024, 1024); }))
                hub += pr.severity == "warning" && pr.message.find("MiB (estimated)") != std::string::npos && pr.field == "rooms/0";
            assert(hub == (shared ? 0u : 1u));
        }
    }

    // the gates with their camera shots (mod_stages_events.h): words, the recipe's events, map events, Check
    {
        const char* gates = R"({"stages": [{
          "id": "gates", "template": "Cave01", "kind": "dungeon", "entrance": {"stage": "sea", "room": 34, "point": 1},
          "rooms": [
            {"room": 0, "ground": "assets/a.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}],
             "actors": [
               {"id": "plate", "actor": "floor_switch", "sets": "open-shutter", "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "crystal", "actor": "crystal_switch", "sets": "drop", "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "door", "actor": "shutter", "switch": "open-shutter", "position": {"x": 1000, "y": 0, "z": 0}, "angle": 90},
               {"id": "door2", "actor": "shutter", "switch": 9, "position": {"x": -1000, "y": 0, "z": 500}, "angle": 0},
               {"id": "earth", "actor": "shutter", "variant": "earth", "switch": "open-shutter", "position": {"x": 0, "y": 0, "z": 2000}, "angle": 180},
               {"id": "gate", "actor": "big_gate", "switch": 9, "position": {"x": 0, "y": 0, "z": -3000}, "camera": {"seconds": 4}},
               {"id": "ladder", "actor": "drop_ladder", "switch": "drop", "length_m": 9, "position": {"x": 300, "y": 400, "z": 0}, "angle": 90,
                "camera": {"position": {"x": 300, "y": 600, "z": 1200}, "target": {"x": 300, "y": 300, "z": 0}, "seconds": 2.5}},
               {"id": "quiet", "actor": "drop_ladder", "switch": "drop", "cutscene": false, "position": {"x": 600, "y": 400, "z": 0}},
               {"id": "stairs", "actor": "rising_stairs", "switch": 9, "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "tall", "actor": "rising_stairs", "switch": 9, "tall": true, "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "bridge", "actor": "light_bridge", "switch": "drop", "position": {"x": 0, "y": 0, "z": 0}},
               {"id": "fire", "actor": "fire", "stops_on": "drop", "position": {"x": 0, "y": 0, "z": 0}}]}
          ]
        }]})";
        std::vector<Stage> m;
        std::string w;
        if (!parse(parse_json(gates), m, w)) fprintf(stderr, "gates: %s\n", w.c_str());
        assert(parse(parse_json(gates), m, w));
        const Stage& g = m[0];
        const unsigned open = g.switches.at("open-shutter"), drop = g.switches.at("drop");
        const Value r = recipe(g, "Zgate000", {{"gates", "Zgate000"}}, [](const std::string& p) { return p; });
        const auto& acts = r.get("rooms").array[0].get("actors").array;
        auto word = [&](size_t i) { return uint32_t(acts[i].get("params").number); };
        auto name = [&](size_t i) { return acts[i].get("name").string(); };
        assert(name(2) == "Htobi1" && word(2) == open && name(3) == "Htobi1" && word(3) == 9);   // type 0, the switch
        assert(name(4) == "Htobi3" && word(4) == open);
        assert(name(5) == "Htetu1" && word(5) == 9);
        // Mhsg: type 1 (9 m), the switch at p >> 8, its map event byte at p >> 16 (the builder fills it in)
        assert(name(6) == "Mhsg9" && word(6) == (0xFFu << 16 | drop << 8 | 1u) && acts[6].get("evnt").string() == "MODGATE00" &&
               acts[6].get("evnt_shift").number == 16);
        assert(name(7) == "Mhsg6" && word(7) == (0xFFu << 16 | drop << 8) && acts[7].get("evnt").type == Value::Null);  // no shot: no event
        assert(name(8) == "Msdan" && word(8) == (0xFFu << 24 | 9u) && acts[8].get("evnt").string() == "MODGATE01" && acts[8].get("evnt_shift").number == 24);
        assert(word(9) == (0xFFu << 24 | 1u << 16 | 9u) && acts[9].get("evnt").type == Value::Null);  // tall: no shot (as the game's)
        assert(name(10) == "Gbrg00" && word(10) == drop);
        // a fire that goes out on a switch: type 0, the switch (its fire_off_cam_ws shot is the template's own event)
        assert(name(11) == "Fire" && word(11) == (0xFu << 20 | 31u << 12 | 0xF00u | drop));
        // the events: the shared fixed names once (two tower shutters, one HYSDOOROPEN), the map events per gate
        std::map<std::string, Value> ev;
        for (const auto& e : r.get("events").array) ev[e.get("name").string()] = e;
        assert(ev.size() == 8 && ev.count("HYSDOOROPEN") && ev.count("R04DOOROPEN") && ev.count("R04DOORCLOSE") && ev.count("htetu1_open") &&
               ev.count("MODGATE00") && ev.count("MODGATE01") && ev.count("EFFAPPEAR") && ev.count("BRIDGE_DISAPPEAR"));
        assert(ev["HYSDOOROPEN"].get("staff").get("name").string() == "Htobi1" && ev["HYSDOOROPEN"].get("staff").get("actions").array[0].string() == "OPEN");
        assert(ev["R04DOORCLOSE"].get("staff").get("actions").array[0].string() == "CLOSE" && ev["R04DOOROPEN"].get("priority").number == 240);
        assert(ev["htetu1_open"].get("staff").type == Value::Null && ev["htetu1_open"].get("hold").number == 120);  // 4 s
        assert(ev["MODGATE00"].get("map").boolean && ev["MODGATE01"].get("dummies").array[0].string() == "MsdanSb");
        // the ladder's camera, given in the room, in its frame: the ladder faces +x (angle 90), so the room's +z is its -x
        const auto& c = ev["MODGATE00"].get("center").array;
        const auto& e = ev["MODGATE00"].get("eye").array;
        assert(c[0].number == 0 && c[1].number == -100 && c[2].number == 0 && e[0].number == -1200 && e[1].number == 200 && e[2].number == 0);
        assert(ev["MODGATE00"].get("hold").number == 75 && ev["MODGATE00"].get("move").number == kCameraFrames);
        // the editor's view of them (mod_stages_scenes.h, gap 9): one stage scene per event, its camera back in the world,
        // previewed through the switch that makes the gate order it
        {
            const auto scenes = stage_scenes(g);
            assert(scenes.size() == 8);
            const StageScene* ladder = nullptr;
            const StageScene* tower = nullptr;
            for (const auto& sc : scenes) {
                if (sc.event == "MODGATE00") ladder = &sc;
                if (sc.event == "HYSDOOROPEN") tower = &sc;
            }
            assert(ladder && ladder->id == "stage:gates/MODGATE00" && ladder->kind == "gate" && ladder->actor_id == "ladder" && ladder->preview_switch == int(drop));
            assert(std::fabs(ladder->eye[0] - 300) < 1e-6 && std::fabs(ladder->eye[1] - 600) < 1e-6 && std::fabs(ladder->eye[2] - 1200) < 1e-6);  // as given
            assert(std::fabs(ladder->hold_seconds - 2.5) < 1e-9 && ladder->cuts.size() == 2);
            assert(tower && tower->actor_id == "door" && tower->preview_switch == int(open) && tower->cuts.size() == 3 && tower->cuts[1].find("OPEN") != std::string::npos);
            const Value v = stage_scene_value(*tower, true);
            assert(v.get("source").string() == "stage_event" && v.get("read_only").boolean && v.get("cuts").array.size() == 3 &&
                   v.get("preview").string().find("switch " + std::to_string(open)) != std::string::npos);
            assert(stage_scene_value(*tower, false).get("camera").type == Value::Null);
        }
        // the frame both ways
        const auto lp = to_gate_frame({300, 600, 1200}, {300, 400, 0}, 90);
        const auto wp = from_gate_frame(lp, {300, 400, 0}, 90);
        assert(std::fabs(wp[0] - 300) < 1e-6 && std::fabs(wp[1] - 600) < 1e-6 && std::fabs(wp[2] - 1200) < 1e-6);
        // no gates: no events
        {
            std::vector<Stage> plain;
            assert(parse(parse_json(kValid), plain, w));
            assert(recipe(plain[1], "Zoth0000", {{"chamber", "Zcha0000"}, {"other", "Zoth0000"}}, [](const std::string& p) { return p; }).get("events").type == Value::Null);
        }
        // Check: two tower shutters with different shots share HYSDOOROPEN; the same offset from each is fine
        auto problems = [](const std::string& text) {
            unsigned n = 0;
            for (const auto& pr : check(parse_json(text), [](const std::string&) { return std::vector<uint8_t>{}; }))
                if (pr.message.find("HYSDOOROPEN") != std::string::npos) ++n;
            return n;
        };
        std::string differ = gates;
        differ.replace(differ.find(R"("switch": 9, "position": {"x": -1000)"), 12, R"("switch": 9, "camera": {"seconds": 3},)");
        assert(problems(gates) == 0 && problems(differ) == 1);
        // the gates' own rules
        auto refused = [&](const std::string& from, const std::string& to, const char* part) {
            std::string t = gates;
            const size_t at = t.find(from);
            assert(at != std::string::npos);
            t.replace(at, from.size(), to);
            std::vector<Stage> o;
            std::string why;
            const bool ok = parse(parse_json(t), o, why);
            if (ok || why.find(part) == std::string::npos) fprintf(stderr, "gates: expected \"%s\", got %s\n", part, ok ? "success" : why.c_str());
            return !ok && why.find(part) != std::string::npos;
        };
        assert(refused(R"("actor": "big_gate", "switch": 9,)", R"("actor": "big_gate",)", "needs \"switch\""));
        assert(refused(R"("actor": "big_gate", "switch": 9,)", R"("actor": "big_gate", "switch": 9, "cutscene": false,)", "camera shot"));
        assert(refused(R"("length_m": 9)", R"("length_m": 7)", "4.5, 6, 9, 12 or 15"));
        assert(refused(R"("length_m": 9)", R"("length_m": 9, "speed": 2)", "moving platforms"));
        assert(refused(R"("variant": "earth")", R"("variant": "fire")", "tower (default), wind or earth"));
        // the earth shutter's own enemies mode (d_a_shutter2, switch 0xFF): no switch; only that shutter; true only
        assert(refused(R"("variant": "earth", "switch": "open-shutter",)", R"("variant": "earth", "opens_when_enemies_dead": true, "switch": "open-shutter",)",
                       "has no \"switch\""));
        assert(refused(R"("id": "door2", "actor": "shutter", "switch": 9,)", R"("id": "door2", "actor": "shutter", "opens_when_enemies_dead": true,)",
                       "the earth shutter's"));
        assert(refused(R"("variant": "earth", "switch": "open-shutter",)", R"("variant": "earth", "opens_when_enemies_dead": false,)", "is true"));
        assert(refused(R"("id": "plate", "actor": "floor_switch", "sets": "open-shutter",)",
                       R"("id": "plate", "actor": "floor_switch", "sets": "open-shutter", "opens_when_enemies_dead": true,)", "field of a gate"));
        {
            std::string t = gates;
            const std::string from = R"("variant": "earth", "switch": "open-shutter",)";
            t.replace(t.find(from), from.size(), R"("variant": "earth", "opens_when_enemies_dead": true,)");
            std::vector<Stage> o;
            std::string why;
            assert(parse(parse_json(t), o, why));
            const Value re = recipe(o[0], "Zgate000", {{"gates", "Zgate000"}}, [](const std::string& p) { return p; });
            const auto& ea = re.get("rooms").array[0].get("actors").array[4];
            assert(ea.get("name").string() == "Htobi3" && uint32_t(ea.get("params").number) == 0xFFu);
            bool open_ev = false, close_ev = false;  // its shots: the game's R04DOOROPEN and R04DOORCLOSE
            for (const auto& e : re.get("events").array) open_ev |= e.get("name").string() == "R04DOOROPEN", close_ev |= e.get("name").string() == "R04DOORCLOSE";
            assert(open_ev && close_ev);
            // before a door it has no switch the door could take as bars
            Stage barred = o[0];
            Door d;
            d.a = d.b = 0, d.lock = "none", d.position = {0, 0, 2100}, d.angle = 180;
            barred.doors.push_back(d);
            const GateBars gb = gate_bars(barred, barred.doors.back());
            assert(gb.conflict.find("opens when the enemies are dead") != std::string::npos);
        }
        assert(refused(R"("camera": {"seconds": 4})", R"("camera": {"seconds": 40})", "0.5 to 20"));
        assert(refused(R"("camera": {"seconds": 4})", R"("camera": {"position": {"x": 0, "y": 0, "z": 0}})", "both position and target"));
        assert(refused(R"("cutscene": false,)", R"("cutscene": false, "camera": {"seconds": 1},)", "takes no \"camera\""));
        assert(refused(R"("tall": true,)", R"("tall": true, "cutscene": true,)", "without a camera shot"));
        assert(refused(R"("id": "plate", "actor": "floor_switch", "sets": "open-shutter",)", R"("id": "plate", "actor": "floor_switch", "sets": "open-shutter", "switch": 3,)",
                       "and the gates"));
        assert(refused(R"("id": "plate", "actor": "floor_switch", "sets": "open-shutter",)", R"("id": "plate", "actor": "floor_switch", "sets": "open-shutter", "tall": true,)",
                       "field of a gate"));
        // Check names a gate's switch nothing sets (switch 9 here: nothing sets it)
        bool unset = false;
        for (const auto& pr : check(parse_json(gates), [](const std::string&) { return std::vector<uint8_t>{}; }))
            unset = unset || (pr.field.find("rooms/0/actors/3") != std::string::npos && pr.message.find("nothing") != std::string::npos);
        assert(unset);
    }

    // a gate before a door (mod_stages_events.h gate_bars): the door takes the gate's switch as its bars on that side,
    // so it offers no A while the gate is shut (else Link is walked into the gate and the door's scene never ends)
    {
        const char* barred = R"({"stages": [{
          "id": "barred", "template": "Siren", "kind": "dungeon", "entrance": {"stage": "sea", "room": 34, "point": 1},
          "rooms": [
            {"room": 0, "ground": "assets/a.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}],
             "actors": [
               {"id": "seal", "actor": "crystal_switch", "sets": "seal", "position": {"x": 0, "y": 0, "z": 500}},
               {"id": "front", "actor": "shutter", "switch": "seal", "position": {"x": 0, "y": 0, "z": 1820}, "angle": 0}]},
            {"room": 1, "ground": "assets/b.glb", "spawns": [{"point": 1, "position": {"x": 0, "y": 0, "z": 3000}}],
             "actors": [
               {"id": "lever", "actor": "crystal_switch", "sets": "lever", "position": {"x": 0, "y": 0, "z": 3000}},
               {"id": "back", "actor": "big_gate", "switch": "lever", "position": {"x": 2000, "y": 0, "z": -380}, "angle": 270},
               {"id": "distant", "actor": "shutter", "switch": "lever", "position": {"x": 4000, "y": 0, "z": 4000}}]},
            {"room": 2, "ground": "assets/c.glb", "spawns": [{"point": 2, "position": {"x": 0, "y": 0, "z": 0}}]}
          ],
          "doors": [{"position": {"x": 0, "y": 0, "z": 1800}, "angle": 0, "rooms": [0, 1]},
                    {"position": {"x": 2000, "y": 0, "z": 0}, "angle": 0, "rooms": [2, 1]},
                    {"position": {"x": -3000, "y": 0, "z": 0}, "angle": 0, "rooms": [0, 2]}]
        }]})";
        std::vector<Stage> b;
        std::string w;
        if (!parse(parse_json(barred), b, w)) fprintf(stderr, "barred: %s\n", w.c_str());
        assert(parse(parse_json(barred), b, w));
        const unsigned seal = b[0].switches.at("seal"), lever = b[0].switches.at("lever");
        const auto doors = recipe(b[0], "Zbar0000", {{"barred", "Zbar0000"}}, [](const std::string& p) { return p; }).get("doors").array;
        // the shutter in room 0 (room a's side): the front bars on its switch (type 0, p & 0xFF)
        assert(uint32_t(doors[0].get("params").number) == (0xFFu << 20 | 0xFFu << 12 | seal));
        // the big gate in room 1, behind door 2 (room b's side): the back bars ((p >> 20) & 0xFF); the distant shutter bars nothing
        assert(uint32_t(doors[1].get("params").number) == (lever << 20 | 0xFFu << 12 | 0xFFu));
        assert(uint32_t(doors[2].get("params").number) == 0x0FFFF0FFu);  // no gate near: as before
        auto door_errors = [](const std::string& text) {
            unsigned n = 0;
            for (const auto& pr : check(parse_json(text), [](const std::string&) { return std::vector<uint8_t>{}; }))
                if (pr.severity == "error" && pr.field.rfind("doors/", 0) == 0 && pr.message.find("softlock") != std::string::npos) ++n;
            return n;
        };
        assert(door_errors(barred) == 0);
        // a gate before a door whose own lock holds that side, or behind a boss door: Check refuses it
        std::string keyed = barred;
        keyed.replace(keyed.find(R"("angle": 0, "rooms": [0, 1]})"), 28, R"("angle": 0, "rooms": [0, 1], "lock": "small_key"})");
        keyed.replace(keyed.find(R"({"id": "seal",)"), 14, R"({"id": "key", "actor": "chest", "item": "small_key", "position": {"x": 0, "y": 0, "z": 0}}, {"id": "seal",)");
        assert(door_errors(keyed) == 1);
        // the door waits while its gate has yet to begin, and no longer: not once the gate's event runs or is over, not for
        // a gate that takes the switch without a shot (a shutter's first steps), not for anything else
        assert(gate_actor("shutter", "") == GateActor::Shutter && gate_actor("shutter", "wind") == GateActor::Shutter &&
               gate_actor("shutter", "earth") == GateActor::EarthShutter && gate_actor("big_gate", "") == GateActor::BigGate && gate_actor("drop_ladder", "") == GateActor::None);
        for (GateActor k : {GateActor::Shutter, GateActor::EarthShutter}) {
            GateState g;
            assert(gate_opening_pending(k, g));  // the switch came on after its step
            g.seen = true, g.order = 1;
            assert(gate_opening_pending(k, g));  // ordered, not begun
            g.in_event = true;
            assert(!gate_opening_pending(k, g));
            g.order = 0;
            assert(!gate_opening_pending(k, g));
            g.in_event = false;
            assert(!gate_opening_pending(k, g));  // open
        }
        GateState fresh;
        fresh.settling = 12;
        assert(!gate_opening_pending(GateActor::Shutter, fresh));
        GateState big;
        assert(gate_opening_pending(GateActor::BigGate, big));
        big.in_event = true;
        assert(!gate_opening_pending(GateActor::BigGate, big));
        big.in_event = false, big.phase = 1;
        assert(!gate_opening_pending(GateActor::BigGate, big));
        assert(!gate_opening_pending(GateActor::None, GateState{}));
    }
    // water that drains and fills on a switch (mod_stages_water.h): the room's "water", its switch, the camera shot's event
    // tag (TagEv) and map event, Check against the col_water faces, and the level's eased motion
    {
        auto glb = [](const std::vector<float>& pos, const std::vector<uint32_t>& idx, const char* material = "col_stone") {
            std::vector<uint8_t> bin;
            auto put = [&](uint32_t v) { for (int k = 0; k < 4; ++k) bin.push_back(uint8_t(v >> (8 * k))); };
            for (float f : pos) { uint32_t u; std::memcpy(&u, &f, 4); put(u); }
            for (uint32_t i : idx) put(i);
            char json[1024];
            std::snprintf(json, sizeof json,
                          R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0,"name":"room_col"}],"meshes":[{"name":"room_col","primitives":[{"attributes":{"POSITION":0},"indices":1,"material":0}]}],"materials":[{"name":"%s"}],"buffers":[{"byteLength":%zu}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":%zu},{"buffer":0,"byteOffset":%zu,"byteLength":%zu}],"accessors":[{"bufferView":0,"componentType":5126,"count":%zu,"type":"VEC3"},{"bufferView":1,"componentType":5125,"count":%zu,"type":"SCALAR"}]})",
                          material, bin.size(), pos.size() * 4, pos.size() * 4, idx.size() * 4, pos.size() / 3, idx.size());
            std::string j = json;
            while (j.size() % 4) j += ' ';
            std::vector<uint8_t> b = {'g', 'l', 'T', 'F', 2, 0, 0, 0, 0, 0, 0, 0};
            auto put32 = [&](uint32_t v) { for (int k = 0; k < 4; ++k) b.push_back(uint8_t(v >> (8 * k))); };
            put32(uint32_t(j.size()));
            for (char c : std::string("JSON")) b.push_back(uint8_t(c));
            b.insert(b.end(), j.begin(), j.end());
            put32(uint32_t(bin.size()));
            b.insert(b.end(), {'B', 'I', 'N', 0});
            b.insert(b.end(), bin.begin(), bin.end());
            const uint32_t total = uint32_t(b.size());
            for (int k = 0; k < 4; ++k) b[8 + k] = uint8_t(total >> (8 * k));
            return b;
        };
        const char* pool = R"({"stages": [{
          "id": "pool", "template": "Siren", "kind": "dungeon", "entrance": {"stage": "sea", "room": 44, "point": 0},
          "rooms": [
            {"room": 0, "ground": "assets/pool.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}],
             "actors": [{"id": "plate", "actor": "floor_switch", "sets": "drain", "position": {"x": 300, "y": 0, "z": 0}}],
             "water": {"switch": "drain", "level": -150, "speed": 1.5,
                       "camera": {"position": {"x": 0, "y": 600, "z": 1200}, "target": {"x": 0, "y": -100, "z": 0}, "seconds": 4}}},
            {"room": 1, "ground": "assets/b.glb", "spawns": [{"point": 1, "position": {"x": 0, "y": 0, "z": 0}}],
             "water": {"switch": "drain", "level": 300, "sound": false}}],
          "doors": [{"position": {"x": 0, "y": 0, "z": 900}, "rooms": [0, 1]}]}]})";
        std::vector<Stage> ws;
        std::string w;
        if (!parse(parse_json(pool), ws, w)) fprintf(stderr, "pool: %s\n", w.c_str());
        assert(parse(parse_json(pool), ws, w));
        const WaterFields& f = ws[0].rooms[0].water;
        const unsigned drain = ws[0].switches.at("drain");
        assert(f.given && f.sw.value == drain && f.level == -150 && f.speed == 1.5 && f.sound && f.has_camera && f.seconds == 4);
        assert(f.shown_switch == 127);  // the shot's tag sets a switch of the game's numbers (it plays once)
        const WaterFields& g = ws[0].rooms[1].water;
        assert(g.given && !g.has_camera && !g.sound && g.shown_switch == 0xFF && g.speed == kWaterSpeedDefault);
        const auto gsw = game_switches(ws[0]);
        assert(gsw.size() == 1 && gsw[0].number == 127 && gsw[0].owner == "rooms/0/water");
        // the recipe: the level for the builder, the tag at the camera's target (its cylinder the largest) and the map event
        const Value rec = recipe(ws[0], "Zpool000", {{"pool", "Zpool000"}}, [](const std::string& p) { return p; });
        assert(rec.get("rooms").array[0].get("water").get("level").number == -150);
        const auto& acts = rec.get("rooms").array[0].get("actors").array;
        const Value& tag = acts.back();
        assert(tag.get("name").string() == "TagEv" && tag.get("tag").string() == "SCOB" && tag.get("evnt").string() == "MODWATER00" && tag.get("evnt_shift").number == 24);
        assert(uint32_t(tag.get("params").number) == (0xFFu << 24 | drain << 16 | 127u << 8 | 0xFFu));
        assert(tag.get("position").array[1].number == -100 && tag.get("angle_z").number == 65535 && tag.get("scale").array[0].number == 255);
        assert(rec.get("rooms").array[1].get("actors").array.empty() && rec.get("rooms").array[1].get("water").get("level").number == 300);
        const auto& evs = rec.get("events").array;
        assert(evs.size() == 1 && evs[0].get("name").string() == "MODWATER00" && evs[0].get("map").boolean);
        assert(evs[0].get("eye").array[0].number == 0 && evs[0].get("eye").array[1].number == 700 && evs[0].get("eye").array[2].number == 1200);
        assert(evs[0].get("center").array[1].number == 0 && evs[0].get("hold").number == 120);
        // the manifest's rules
        auto refused = [&](const std::string& from, const std::string& to, const std::string& part) {
            std::string t = pool;
            t.replace(t.find(from), from.size(), to);
            std::vector<Stage> o;
            std::string why;
            const bool ok = parse(parse_json(t), o, why);
            if (ok || why.find(part) == std::string::npos) fprintf(stderr, "water: expected \"%s\", got %s\n", part.c_str(), ok ? "success" : why.c_str());
            return !ok && why.find(part) != std::string::npos;
        };
        assert(refused(R"("level": 300, "sound": false)", R"("sound": false)", "needs \"level\""));
        assert(refused(R"("switch": "drain", "level": 300)", R"("level": 300)", "needs \"switch\""));
        assert(refused(R"("speed": 1.5)", R"("speed": 9)", "0.25 to 5"));
        assert(refused(R"("sound": false)", R"("sound": false, "rate": 2)", "not \"rate\""));
        assert(refused(R"("seconds": 4)", R"("seconds": 40)", "0.5 to 20"));
        assert(refused(R"("target": {"x": 0, "y": -100, "z": 0})", R"("target": {"x": 0, "y": 590, "z": 1200})", "50 units"));
        assert(refused(R"("ground": "assets/b.glb")", R"("ground": "kit")", "kit room"));
        // a light layer on the water (an extra material marked with_water): kept, written to the builder's recipe, only with
        // the room's moving water
        {
            std::string t = pool;
            const std::string at = R"("ground": "assets/pool.glb",)";
            t.replace(t.find(at), at.size(), at + R"( "extra_materials": {"water_light": {"from": "lambert103_v", "textures": {"R_02water18": "stage-tex/l.png"}, "blend": "add", "with_water": true}},)");
            std::vector<Stage> o;
            std::string why;
            if (!parse(parse_json(t), o, why)) fprintf(stderr, "with_water: %s\n", why.c_str());
            assert(parse(parse_json(t), o, why) && o[0].rooms[0].extra_materials.at("water_light").with_water);
            const Value r2 = recipe(o[0], "Zpool000", {{"pool", "Zpool000"}}, [](const std::string& p) { return p; });
            assert(r2.get("rooms").array[0].get("extra_materials").get("water_light").get("with_water").boolean);
            std::string u = t;
            u.replace(u.find(R"("with_water": true)"), 18, R"("with_water": 1)");
            assert(!parse(parse_json(u), o, why) && why.find("with_water is true or false") != std::string::npos);
            std::string dry = t;  // room 1 has water too: take the water off room 0
            const std::string wat = R"(,
             "water": {"switch": "drain", "level": -150, "speed": 1.5,
                       "camera": {"position": {"x": 0, "y": 600, "z": 1200}, "target": {"x": 0, "y": -100, "z": 0}, "seconds": 4}})";
            assert(dry.find(wat) != std::string::npos);
            dry.erase(dry.find(wat), wat.size());
            assert(!parse(parse_json(dry), o, why) && why.find("with_water needs the room's") != std::string::npos);
        }
        // Check: the water's switch is read (no "nothing reads" warning on the plate); its col_water and how far it moves
        std::vector<float> pos = {-5, 0, -5, 5, 0, -5, 5, 0, 5, -5, 0, 5};
        const std::vector<uint32_t> quad = {0, 2, 1, 0, 3, 2};
        const auto water = glb(pos, quad, "col_water"), stone = glb(pos, quad, "col_stone");
        auto water_errors = [&](const std::string& text, const std::vector<uint8_t>& bytes) {
            std::string all;
            for (const auto& pr : check(parse_json(text), [&](const std::string&) { return bytes; })) {
                assert(!(pr.message.find("which nothing reads") != std::string::npos && pr.field == "rooms/0/actors/0"));
                if (pr.severity == "error" && pr.field.find("/water") != std::string::npos) all += pr.message + "\n";
            }
            return all;
        };
        assert(water_errors(pool, water).empty());
        assert(water_errors(pool, stone).find("has none") != std::string::npos);
        std::string shallow = pool;
        shallow.replace(shallow.find(R"("level": -150)"), 13, R"("level": -5)");
        assert(water_errors(shallow, water).find("modelled height 0") != std::string::npos);
        // a plate that sets the switch farther than 25.5 m from the shot's target: a warning (the tag would not see Link)
        std::string far_plate = pool;
        far_plate.replace(far_plate.find(R"("x": 300, "y": 0, "z": 0})"), 25, R"("x": 4000, "y": 0, "z": 0})");
        bool warned = false;
        for (const auto& pr : check(parse_json(far_plate), [&](const std::string&) { return water; }))
            warned |= pr.severity == "warning" && pr.field == "rooms/0/water" && pr.message.find("25.5 m") != std::string::npos;
        assert(warned);
        // the motion: up to `speed` m/s, eased in and out, it ends exactly at its target, and it turns back smoothly
        WaterMotion m;
        unsigned steps = 0;
        double fastest = 0;
        while (water_step(m, -200, 1) && steps < 1000) ++steps, fastest = std::max(fastest, std::fabs(m.velocity));
        assert(m.offset == -200 && m.velocity == 0 && fastest <= 100.0 / 30 + 1e-9 && fastest > 3);
        assert(steps > 60 && steps < 90);  // 2 m at 1 m/s: a little over 2 s with its easing
        m = WaterMotion{};
        for (int i = 0; i < 20; ++i) water_step(m, -500, 2);
        const double v = m.velocity;
        assert(v < 0);
        water_step(m, 0, 2);  // the switch goes off on the way down: it slows first
        assert(m.velocity > v && m.velocity < 0);
        while (water_step(m, 0, 2)) {}
        assert(m.offset == 0);
        assert(water_event_name(3) == "MODWATER03");
    }
    // a crystal switch's camera shot (mod_stages_puzzle.h): the game's event type, a map event of its own, a game-set switch
    // that keeps it from playing again; a crystal without one stays as it was
    {
        const char* alcove = R"({"stages": [{
          "id": "alcove", "template": "Siren", "kind": "dungeon", "entrance": {"stage": "sea", "room": 44, "point": 0},
          "rooms": [
            {"room": 0, "ground": "assets/a.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}],
             "actors": [
               {"id": "plain", "actor": "crystal_switch", "sets": "other", "seconds": 5, "position": {"x": 900, "y": 0, "z": 0}},
               {"id": "c7", "actor": "crystal_switch", "sets": "unlock", "seconds": 6, "position": {"x": 100, "y": 20, "z": -300}, "angle": 90,
                "camera": {"position": {"x": 400, "y": 320, "z": -700}, "target": {"x": -1500, "y": 60, "z": -900}, "seconds": 2.5}},
               {"id": "box", "actor": "chest", "item": "green_rupee", "locked_until_switch": "unlock", "position": {"x": -1500, "y": 0, "z": -900}},
               {"id": "box2", "actor": "chest", "item": "green_rupee", "locked_until_switch": "other", "position": {"x": -1500, "y": 0, "z": 900}}]},
            {"room": 1, "ground": "assets/b.glb", "spawns": [{"point": 1, "position": {"x": 0, "y": 0, "z": 0}}],
             "actors": [{"id": "guard", "actor": "chuchu", "position": {"x": 0, "y": 0, "z": 0}}]}],
          "doors": [{"position": {"x": 0, "y": 0, "z": 900}, "rooms": [1, 0], "lock": "enemies"}]}]})";
        std::vector<Stage> cs;
        std::string w;
        if (!parse(parse_json(alcove), cs, w)) fprintf(stderr, "alcove: %s\n", w.c_str());
        assert(parse(parse_json(alcove), cs, w));
        const PuzzleFields& c7 = cs[0].rooms[0].actors[1].puzzle;
        assert(c7.camera.given && c7.camera.seconds == 2.5 && c7.camera.position[1] == 320 && c7.camera.target[0] == -1500);
        assert(!cs[0].rooms[0].actors[0].puzzle.camera.given && cs[0].rooms[0].actors[0].puzzle.shown_switch == 0xFF);
        assert(cs[0].doors[0].switch_no == 127 && c7.shown_switch == 126);  // after every other number the game sets
        const auto gsw = game_switches(cs[0]);
        assert(gsw.size() == 2 && gsw[1].number == 126 && gsw[1].owner == "rooms/0/actors/1" && gsw[1].what == "crystal_switch c7: its camera shot shown");
        const Value rec = recipe(cs[0], "Zalcove0", {{"alcove", "Zalcove0"}}, [](const std::string& p) { return p; });
        const auto& acts = rec.get("rooms").array[0].get("actors").array;
        const unsigned unlock = cs[0].switches.at("unlock"), other = cs[0].switches.at("other");
        assert(acts.size() == 4);  // no actor of its own: the crystal starts the event
        assert(uint32_t(acts[0].get("params").number) == (10u << 20 | 0xFF00u | other) && acts[0].get("evnt").type == Value::Null);
        assert(uint32_t(acts[1].get("params").number) == (12u << 20 | 1u << 16 | 0xFF00u | unlock));
        assert(acts[1].get("evnt").string() == "MODCRYSTAL00" && acts[1].get("evnt_shift").number == 8);
        const auto& evs = rec.get("events").array;
        assert(evs.size() == 1 && evs[0].get("name").string() == "MODCRYSTAL00" && evs[0].get("map").boolean && evs[0].get("hold").number == 75);
        assert(evs[0].get("staff").get("name").string() == "SWITCH" && evs[0].get("staff").get("type").number == 10 &&
               evs[0].get("staff").get("actions").array.size() == 1 && evs[0].get("staff").get("actions").array[0].string() == "CHANGE");
        // seen from the crystal (the game turns the offsets by the actor's angle: the manifest's 90 is the crystal's)
        const auto eye = from_gate_frame({evs[0].get("eye").array[0].number, evs[0].get("eye").array[1].number, evs[0].get("eye").array[2].number}, {100, 20, -300}, acts[1].get("angle").number);
        const auto centre = from_gate_frame({evs[0].get("center").array[0].number, evs[0].get("center").array[1].number, evs[0].get("center").array[2].number}, {100, 20, -300}, acts[1].get("angle").number);
        assert(std::hypot(eye[0] - 400, eye[1] - 320, eye[2] + 700) < 2 && std::hypot(centre[0] + 1500, centre[1] - 60, centre[2] + 900) < 2);
        // shown: the plain type, the rest of the word kept; and back (a stage save reset by the editor)
        const uint32_t word = 12u << 20 | 1u << 16 | 7u << 8 | unlock;
        assert(crystal_type(word, true) == (12u << 20 | 7u << 8 | unlock) && crystal_type(crystal_type(word, true), false) == word && crystal_type(word, false) == word);
        auto refused = [&](const std::string& from, const std::string& to, const std::string& part) {
            std::string t = alcove;
            t.replace(t.find(from), from.size(), to);
            std::vector<Stage> o;
            std::string why;
            const bool ok = parse(parse_json(t), o, why);
            if (ok || why.find(part) == std::string::npos) fprintf(stderr, "crystal shot: expected \"%s\", got %s\n", part.c_str(), ok ? "success" : why.c_str());
            return !ok && why.find(part) != std::string::npos;
        };
        assert(refused(R"("sets": "unlock", )", "", "needs \"sets\""));
        assert(refused(R"("seconds": 2.5)", R"("seconds": 25)", "0.5 to 20"));
        assert(refused(R"("seconds": 2.5)", R"("speed": 1)", "not \"speed\""));
        assert(refused(R"("position": {"x": 400, "y": 320, "z": -700}, )", "", "needs position and target"));
        assert(refused(R"("target": {"x": -1500, "y": 60, "z": -900})", R"("target": {"x": 400, "y": 320, "z": -690})", "50 units"));
        assert(refused(R"("actor": "chest", "item": "green_rupee",)", R"("actor": "chest", "item": "green_rupee", "camera": {"seconds": 2},)", "or a crystal_switch"));
        // Check: nothing to say here; a chest that appears has the game's own shot: two in a row
        auto warned = [&](const std::string& text) {
            for (const auto& pr : check(parse_json(text), [](const std::string&) { return std::vector<uint8_t>(); }))
                if (pr.field == "rooms/0/actors/1/camera" && pr.severity == "warning" && pr.message.find("box") != std::string::npos) return true;
            return false;
        };
        assert(!warned(alcove));
        std::string appears = alcove;
        appears.replace(appears.find("locked_until_switch"), 19, "appears_on_switch");
        assert(warned(appears));
    }
    // camera zones (mod_stages_cameras.h): the room's "cameras", the recipe's camera list (the game's camera types and
    // arrows), the manifest's rules and Check against the floor
    {
        auto glb = [](const std::vector<float>& pos, const std::vector<uint32_t>& idx) {
            std::vector<uint8_t> bin;
            auto put = [&](uint32_t v) { for (int k = 0; k < 4; ++k) bin.push_back(uint8_t(v >> (8 * k))); };
            for (float f : pos) { uint32_t u; std::memcpy(&u, &f, 4); put(u); }
            for (uint32_t i : idx) put(i);
            char json[1024];
            std::snprintf(json, sizeof json,
                          R"({"asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0,"name":"room"}],"meshes":[{"name":"room","primitives":[{"attributes":{"POSITION":0},"indices":1,"material":0}]}],"materials":[{"name":"stone"}],"buffers":[{"byteLength":%zu}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":%zu},{"buffer":0,"byteOffset":%zu,"byteLength":%zu}],"accessors":[{"bufferView":0,"componentType":5126,"count":%zu,"type":"VEC3"},{"bufferView":1,"componentType":5125,"count":%zu,"type":"SCALAR"}]})",
                          bin.size(), pos.size() * 4, pos.size() * 4, idx.size() * 4, pos.size() / 3, idx.size());
            std::string j = json;
            while (j.size() % 4) j += ' ';
            std::vector<uint8_t> b = {'g', 'l', 'T', 'F', 2, 0, 0, 0, 0, 0, 0, 0};
            auto put32 = [&](uint32_t v) { for (int k = 0; k < 4; ++k) b.push_back(uint8_t(v >> (8 * k))); };
            put32(uint32_t(j.size()));
            for (char c : std::string("JSON")) b.push_back(uint8_t(c));
            b.insert(b.end(), j.begin(), j.end());
            put32(uint32_t(bin.size()));
            b.insert(b.end(), {'B', 'I', 'N', 0});
            b.insert(b.end(), bin.begin(), bin.end());
            const uint32_t total = uint32_t(b.size());
            for (int k = 0; k < 4; ++k) b[8 + k] = uint8_t(total >> (8 * k));
            return b;
        };
        const char* shaft = R"({"stages": [{
          "id": "shaft", "template": "Siren", "kind": "dungeon", "entrance": {"stage": "sea", "room": 44, "point": 0},
          "rooms": [
            {"room": 0, "ground": "assets/shaft.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}],
             "cameras": [
               {"id": "stair", "box": {"min": {"x": -260, "y": -1100, "z": -260}, "max": {"x": 260, "y": 50, "z": 260}}, "style": "look_at_link",
                "path": [{"at": {"x": 0, "y": 0, "z": 145}, "eye": {"x": -150, "y": 250, "z": 150}},
                         {"at": {"x": 0, "y": -500, "z": -145}, "eye": {"x": 150, "y": -250, "z": -150}}], "smooth": true, "fov": 70, "stick_follows_camera": true},
               {"id": "hall", "box": {"min": {"x": -500, "y": -10, "z": 300}, "max": {"x": 500, "y": 10, "z": 900}}, "style": "fixed",
                "eye": {"x": 0, "y": 300, "z": 900}, "target": {"x": 0, "y": 0, "z": 300}, "blend_frames": 20},
               {"id": "ring", "box": {"min": {"x": 1000, "y": -10, "z": -10}, "max": {"x": 1500, "y": 10, "z": 10}}, "style": "tower",
                "axis": {"x": 1200, "y": 0, "z": 0}},
               {"id": "tight", "box": {"min": {"x": 2000, "y": -10, "z": -10}, "max": {"x": 2500, "y": 10, "z": 10}}, "style": "follow", "variant": "corridor"}]}]}]})";
        std::vector<Stage> cs;
        std::string w;
        if (!parse(parse_json(shaft), cs, w)) fprintf(stderr, "shaft: %s\n", w.c_str());
        assert(parse(parse_json(shaft), cs, w));
        const auto& zones = cs[0].rooms[0].cameras;
        assert(zones.size() == 4 && zones[0].path.size() == 2 && zones[0].smooth && zones[0].fov == 70 && zones[1].blend == 20);
        assert(zones[2].variant == "inside" && zones[3].variant == "corridor" && camera_shot_count(zones[0]) == 2 && camera_shot_count(zones[1]) == 1);
        // the camera's entry of the room's list (mRoomMapToolCameraIdx) back to its zone: the path's eyes are entries 0 and 1
        assert(zones[0].stick_follows_camera && !zones[1].stick_follows_camera);
        assert(camera_zone_of_entry(zones, 0) == &zones[0] && camera_zone_of_entry(zones, 1) == &zones[0] && camera_zone_of_entry(zones, 2) == &zones[1]);
        assert(camera_zone_of_entry(zones, 4) == &zones[3] && !camera_zone_of_entry(zones, 5) && !camera_zone_of_entry(zones, -1) && !camera_zone_of_entry(zones, 0xFF));
        // the fixed shot's arrow angles: 300 up, 600 away towards -z: about 26.6 degrees down, heading 180
        const auto ang = camera_angles(zones[1].eye, zones[1].target);
        assert(std::fabs(ang[0] - 26.565) < 0.01 && std::fabs(std::fabs(ang[1]) - 180) < 1e-9);
        const Value rec = recipe(cs[0], "Zshaft00", {{"shaft", "Zshaft00"}}, [](const std::string& p) { return p; });
        const auto& rz = rec.get("rooms").array[0].get("cameras").array;
        assert(rz.size() == 4);
        const auto& s0 = rz[0].get("shots").array;
        assert(s0.size() == 2 && s0[0].get("type").string() == "SmoothFixdPosC" && s0[1].get("eye").array[1].number == -250 && s0[1].get("at").array[1].number == -500);
        assert(s0[0].get("fov").number == 70 && s0[0].get("frames").type == Value::Null);
        assert(rz[0].get("min").array[1].number == -1100 && rz[0].get("max").array[0].number == 260);
        const auto& s1 = rz[1].get("shots").array;
        assert(s1.size() == 1 && s1[0].get("type").string() == "FixdFrm" && s1[0].get("frames").number == 20 && s1[0].get("eye").array[2].number == 900);
        assert(std::fabs(s1[0].get("angle").array[0].number - 26.565) < 0.01);
        const auto& s2 = rz[2].get("shots").array;
        assert(s2[0].get("type").string() == "MajTower" && s2[0].get("eye").array[0].number == 1200);
        const auto& s3 = rz[3].get("shots").array;
        assert(s3[0].get("type").string() == "Corridor" && s3[0].get("eye").type == Value::Null);
        // a room without zones has no "cameras" in its recipe
        Stage plain = cs[0];
        plain.rooms[0].cameras.clear();
        assert(recipe(plain, "Zshaft00", {{"shaft", "Zshaft00"}}, [](const std::string& p) { return p; }).get("rooms").array[0].get("cameras").type == Value::Null);
        // the manifest's rules
        auto refused = [&](const std::string& from, const std::string& to, const std::string& part) {
            std::string t = shaft;
            assert(t.find(from) != std::string::npos);
            t.replace(t.find(from), from.size(), to);
            std::vector<Stage> o;
            std::string why;
            const bool ok = parse(parse_json(t), o, why);
            if (ok || why.find(part) == std::string::npos) fprintf(stderr, "cameras: expected \"%s\", got %s\n", part.c_str(), ok ? "success" : why.c_str());
            return !ok && why.find(part) != std::string::npos;
        };
        assert(refused(R"("style": "fixed")", R"("style": "orbit")", "fixed, look_at_link, tower or follow"));
        assert(refused(R"("target": {"x": 0, "y": 0, "z": 300})", R"("target": {"x": 0, "y": 0, "z": 300}, "axis": {"x": 0, "y": 0, "z": 0})", "\"axis\" is not a field of a fixed camera"));
        assert(refused(R"("eye": {"x": 0, "y": 300, "z": 900}, "target")", R"("target")", "needs \"eye\""));
        assert(refused(R"("target": {"x": 0, "y": 0, "z": 300})", R"("target": {"x": 0, "y": 0, "z": 900})", "straight up or down"));
        assert(refused(R"("variant": "corridor")", R"("variant": "tunnel")", "corridor, passage"));
        assert(refused(R"("axis": {"x": 1200, "y": 0, "z": 0})", R"("axis": {"x": 1200, "y": 0, "z": 0}, "variant": "spiral")", "outside, above, inside"));
        assert(refused(R"("variant": "corridor")", R"("variant": "corridor", "fov": 60)", "are for fixed and look_at_link"));
        assert(refused(R"("variant": "corridor")", R"("variant": "corridor", "stick_follows_camera": true)", "are for fixed and look_at_link"));
        assert(refused(R"("stick_follows_camera": true)", R"("stick_follows_camera": 1)", "true or false"));
        assert(refused(R"("smooth": true, "fov": 70)", R"("smooth": true, "fov": 170)", "20 to 120"));
        assert(refused(R"("id": "ring")", R"("id": "hall")", "duplicate camera zone id hall"));
        assert(refused(R"("min": {"x": 1000, "y": -10, "z": -10}, "max": {"x": 1500)", R"("min": {"x": 1000, "y": -10, "z": -10}, "max": {"x": 900)", "min below max"));
        assert(refused(R"("style": "look_at_link",)", R"("style": "look_at_link", "eye": {"x": 0, "y": 0, "z": 0},)", "an \"eye\", or a \"path\""));
        assert(refused(R"("path": [{"at": {"x": 0, "y": 0, "z": 145}, )", R"("path": [{"at": {"x": 0, "y": 0, "z": 145}, "near": 1, )", "each eye of the path"));
        // Check: a zone whose box holds no floor is an error; overlapping boxes and a path eye outside its box warn
        std::vector<float> pos = {-2.5f, 0, -2.5f, 2.5f, 0, -2.5f, 2.5f, 0, 2.5f, -2.5f, 0, 2.5f};  // metres: the shaft's floor
        const auto floor = glb(pos, {0, 2, 1, 0, 3, 2});
        std::string errors, warnings;
        for (const auto& pr : check(parse_json(shaft), [&](const std::string&) { return floor; })) {
            if (pr.field.find("/cameras/") == std::string::npos) continue;
            (pr.severity == "error" ? errors : warnings) += pr.field + ": " + pr.message + "\n";
        }
        // the stair's box holds the floor; the others hold none of it
        assert(errors.find("rooms/0/cameras/0") == std::string::npos && errors.find("rooms/0/cameras/1/box") != std::string::npos &&
               errors.find("rooms/0/cameras/3/box") != std::string::npos);
        assert(warnings.find("path/1/at") == std::string::npos);
        std::string overlap = shaft;
        const std::string hall_min = R"("min": {"x": -500, "y": -10, "z": 300})";
        overlap.replace(overlap.find(hall_min), hall_min.size(), R"("min": {"x": -500, "y": -10, "z": 200})");
        bool warned = false;
        for (const auto& pr : check(parse_json(overlap), [&](const std::string&) { return floor; }))
            warned |= pr.severity == "warning" && pr.field == "rooms/0/cameras/1/box" && pr.message.find("overlaps camera zone stair") != std::string::npos;
        assert(warned);
    }
    // the enemies' groups (the game's ALLdie, d_a_alldie): "sets" on every enemy (an Armos has no death switch of its
    // own: a one-enemy ALLdie above it; a Wizzrobe's own, (p >> 8) & 0xFF), an enemies_dead_switch for a group or the
    // whole room, an earth shutter that waits for a group; Check: a group nothing is in, a group nothing waits for
    {
        const std::string court = R"({"stages": [{"id": "court", "template": "Cave01", "entrance": {"stage": "sea", "room": 34, "point": 1},
          "rooms": [{"room": 0, "ground": "assets/court.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}],
            "actors": [
              {"id": "w1", "actor": "armos", "position": {"x": -800, "y": 0, "z": -1200}, "group": "court", "sets": "first-down"},
              {"id": "w2", "actor": "armos", "position": {"x": 800, "y": 0, "z": -1200}, "group": "court"},
              {"id": "op", "actor": "bokoblin", "position": {"x": 3000, "y": 0, "z": 3000}, "sets": "lamp-off"},
              {"id": "wz", "actor": "wizzrobe", "position": {"x": 0, "y": 0, "z": 2000}, "sets": "wz-down"},
              {"id": "clear", "actor": "enemies_dead_switch", "position": {"x": 0, "y": 0, "z": 0}, "group": "court", "sets": "court-clear"},
              {"id": "room-clear", "actor": "enemies_dead_switch", "position": {"x": 100, "y": 0, "z": 0}, "sets": "room-clear"},
              {"id": "lane", "actor": "shutter", "variant": "earth", "position": {"x": 0, "y": 0, "z": 720}, "opens_when_enemies_dead": "court"},
              {"id": "keep", "actor": "big_gate", "position": {"x": 0, "y": 0, "z": -2000}, "switch": "court-clear"},
              {"id": "gate2", "actor": "big_gate", "position": {"x": 600, "y": 0, "z": -2000}, "switch": "first-down"},
              {"id": "gate3", "actor": "big_gate", "position": {"x": 900, "y": 0, "z": -2000}, "switch": "lamp-off"},
              {"id": "gate4", "actor": "big_gate", "position": {"x": 1200, "y": 0, "z": -2000}, "switch": "wz-down"},
              {"id": "gate5", "actor": "big_gate", "position": {"x": 1500, "y": 0, "z": -2000}, "switch": "room-clear"}]}]}]})";
        std::vector<Stage> o;
        std::string why;
        if (!parse(parse_json(court), o, why)) fprintf(stderr, "court: %s\n", why.c_str());
        assert(parse(parse_json(court), o, why));
        const auto& acts = o[0].rooms[0].actors;
        assert(acts[0].puzzle.group == "court" && acts[0].puzzle.sets.given() && acts[4].puzzle.group == "court" && acts[6].gate.group == "court");
        const unsigned first = acts[0].puzzle.sets.value, clear = acts[4].puzzle.sets.value, room_clear = acts[5].puzzle.sets.value, wz = acts[3].puzzle.sets.value;
        const unsigned lane_sw = acts[6].gate.group_switch;
        assert(lane_sw < 0xFF && lane_sw >= kPackageSwitches);  // one of the switches the game sets for itself
        const Value re = recipe(o[0], "Zcourt0", {{"court", "Zcourt0"}}, [](const std::string& p) { return p; });
        unsigned alldie = 0, grouped = 0;
        bool armos_one = false, shutter_one = false, room_one = false, group_one = false, lane_on_switch = false, wz_own = false;
        for (const auto& e : re.get("rooms").array[0].get("actors").array) {
            const uint32_t prm = uint32_t(e.get("params").number);
            const auto& pos = e.get("position").array;
            if (e.get("name").string() == "ALLdie") {
                ++alldie;
                grouped += ((prm >> 16) & 0xFF) == kGroupMarker;
                const unsigned sw = (prm >> 8) & 0xFF;
                // the Armos's one-enemy group: kAlldieLift above it, its "sets"
                armos_one |= sw == first && pos[0].number == -800 && pos[1].number == kAlldieLift && ((prm >> 16) & 0xFF) == kGroupMarker;
                shutter_one |= sw == lane_sw && pos[2].number == 720 && pos[1].number == kAlldieLift;
                group_one |= sw == clear && pos[1].number == 0 && ((prm >> 16) & 0xFF) == kGroupMarker;
                room_one |= sw == room_clear && ((prm >> 16) & 0xFF) == 0xFF && (prm & 0xFF) == 0xFF && (prm >> 24) == 0xFF;  // the game's own
            }
            if (e.get("name").string() == "Htobi3") lane_on_switch = (prm & 0xFF) == lane_sw;
            if (e.get("name").string() == "wiz_r") wz_own = ((prm >> 8) & 0xFF) == wz;
        }
        // four: the Armos's, the shutter's, the group's switch, the room's; no ALLdie for the bokoblin (its own death switch)
        assert(alldie == 4 && grouped == 3 && armos_one && shutter_one && group_one && room_one && lane_on_switch && wz_own);
        // Check: fine as it is; a group nobody is in; a group nothing waits for
        auto msgs = [](const std::string& t) {
            std::string all;
            for (const auto& pr : check(parse_json(t), [](const std::string&) { return std::vector<uint8_t>{}; })) all += pr.severity + ": " + pr.message + "\n";
            return all;
        };
        assert(msgs(court).find("group") == std::string::npos);
        std::string nobody = court;
        const std::string watcher = R"("group": "court", "sets": "court-clear")";
        nobody.replace(nobody.find(watcher), watcher.size(), R"("group": "keep", "sets": "court-clear")");
        assert(msgs(nobody).find("waits for the enemies of group \"keep\", but no enemy") != std::string::npos);
        std::string idle = court;
        const std::string member = R"("group": "court"},)";
        idle.replace(idle.find(member), member.size(), R"("group": "spare"},)");
        assert(msgs(idle).find("group \"spare\": nothing waits for it") != std::string::npos);
        // the rules: a group is a name; an enemies_dead_switch needs "sets"; a shutter's group is a name
        auto bad = [&](const std::string& from, const std::string& to, const char* part) {
            std::string t = court;
            const size_t at = t.find(from);
            assert(at != std::string::npos);
            t.replace(at, from.size(), to);
            std::vector<Stage> x;
            std::string w;
            const bool ok = parse(parse_json(t), x, w);
            if (ok || w.find(part) == std::string::npos) fprintf(stderr, "groups: expected \"%s\", got %s\n", part, ok ? "success" : w.c_str());
            return !ok && w.find(part) != std::string::npos;
        };
        assert(bad(R"("group": "court"},)", R"("group": "Court Yard"},)", "\"group\" is a name"));
        assert(bad(R"("group": "court", "sets": "court-clear"})", R"("group": "court"})", "needs \"sets\""));
        assert(bad(R"("opens_when_enemies_dead": "court")", R"("opens_when_enemies_dead": "No Way")", "a group's name"));
        assert(bad(R"("id": "keep", "actor": "big_gate", "position")", R"("id": "keep", "actor": "big_gate", "group": "court", "position")", "not a field"));
    }
    // day and night (the game's layers 0 and 1, d_com_inf_game getLayerNo): an actor with "time" goes into its layer's
    // list (the recipe's "layer"), an Armos's own ALLdie with it; a gate, a moving piece or a chest is refused; a switch
    // that waits for night-only enemies without "time" is Check's warning
    {
        const std::string isle = R"({"stages": [{"id": "isle", "template": "Cave01", "entrance": {"stage": "sea", "room": 34, "point": 1},
          "rooms": [{"room": 0, "ground": "assets/isle.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}],
            "actors": [
              {"id": "day-bok", "actor": "bokoblin", "time": "day", "position": {"x": 0, "y": 0, "z": 1000}},
              {"id": "night-bok", "actor": "bokoblin", "time": "night", "position": {"x": 0, "y": 0, "z": 2000}},
              {"id": "night-armos", "actor": "armos", "time": "night", "group": "watch", "sets": "armos-down", "position": {"x": 500, "y": 0, "z": 2000}},
              {"id": "pot", "actor": "pot", "position": {"x": 900, "y": 0, "z": 0}},
              {"id": "watch-over", "actor": "enemies_dead_switch", "group": "watch", "sets": "watch-over", "position": {"x": 0, "y": 0, "z": 0}},
              {"id": "g1", "actor": "big_gate", "switch": "watch-over", "position": {"x": 1500, "y": 0, "z": -2000}},
              {"id": "g2", "actor": "big_gate", "switch": "armos-down", "position": {"x": 1800, "y": 0, "z": -2000}}]}]}]})";
        std::vector<Stage> o;
        std::string why;
        if (!parse(parse_json(isle), o, why)) fprintf(stderr, "isle: %s\n", why.c_str());
        assert(parse(parse_json(isle), o, why) && o[0].rooms[0].actors[0].time == "day" && o[0].rooms[0].actors[1].time == "night" &&
               o[0].rooms[0].actors[3].time.empty());
        const Value re = recipe(o[0], "Zisle00", {{"isle", "Zisle00"}}, [](const std::string& p) { return p; });
        std::map<std::string, int> layers;  // name and z -> layer (-1: none)
        for (const auto& e : re.get("rooms").array[0].get("actors").array)
            layers[e.get("name").string() + "@" + std::to_string(int(e.get("position").array[2].number))] =
                e.get("layer").type == Value::Null ? -1 : int(e.get("layer").number);
        assert(layers.at("Bk@1000") == 0 && layers.at("Bk@2000") == 1 && layers.at("amos2@2000") == 1 && layers.at("ALLdie@2000") == 1 &&
               layers.at("kotubo@0") == -1 && layers.at("ALLdie@0") == -1);
        auto msgs = [](const std::string& t) {
            std::string all;
            for (const auto& pr : check(parse_json(t), [](const std::string&) { return std::vector<uint8_t>{}; })) all += pr.severity + ": " + pr.message + "\n";
            return all;
        };
        assert(msgs(isle).find("only by night: by day it finds none") != std::string::npos);
        std::string fixed = isle;
        const std::string w = R"("id": "watch-over", "actor": "enemies_dead_switch",)";
        fixed.replace(fixed.find(w), w.size(), R"("id": "watch-over", "actor": "enemies_dead_switch", "time": "night",)");
        assert(msgs(fixed).find("finds none") == std::string::npos);
        auto bad = [&](const std::string& from, const std::string& to, const char* part) {
            std::string t = isle;
            t.replace(t.find(from), from.size(), to);
            std::vector<Stage> x;
            std::string w2;
            const bool ok = parse(parse_json(t), x, w2);
            if (ok || w2.find(part) == std::string::npos) fprintf(stderr, "time: expected \"%s\", got %s\n", part, ok ? "success" : w2.c_str());
            return !ok && w2.find(part) != std::string::npos;
        };
        assert(bad(R"("time": "day")", R"("time": "evening")", "\"day\" (6:00 to 18:00) or \"night\""));
        assert(bad(R"("id": "g1", "actor": "big_gate",)", R"("id": "g1", "actor": "big_gate", "time": "night",)", "is there day and night"));
    }
    // switch 0 and the searchlight: the game's searchlight without a lookout Bokoblin turns switch 0 on as it starts
    // (d_a_obj_search _execute, mChildSwitch never set), so in a save group with one no name gets 0; without one the
    // names start at 0 as before (a released package's numbers stay); a number 0 there is Check's error
    {
        auto stage_with = [](const std::string& extra, const std::string& sets) {
            return R"({"stages": [{"id": "lamps", "template": "Cave01", "entrance": {"stage": "sea", "room": 34, "point": 1},
              "rooms": [{"room": 0, "ground": "assets/lamps.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}],
                "actors": [)" + extra + R"({"id": "plate", "actor": "floor_switch", "sets": )" + sets + R"(, "position": {"x": 300, "y": 0, "z": 0}},
                  {"id": "gate", "actor": "big_gate", "switch": )" + sets + R"(, "position": {"x": 900, "y": 0, "z": 0}}]}]}]})";
        };
        const std::string lamp = R"({"id": "lamp", "actor": "searchlight", "caught": {"room": 0, "point": 0}, "position": {"x": 0, "y": 2500, "z": 0},
                                      "path": [{"x": 0, "y": 0, "z": 500}, {"x": 500, "y": 0, "z": 500}]},)";
        std::vector<Stage> o;
        std::string why;
        assert(parse(parse_json(stage_with("", "\"gate-open\"")), o, why) && o[0].switches.at("gate-open") == 0);  // no searchlight: as before
        if (!parse(parse_json(stage_with(lamp, "\"gate-open\"")), o, why)) fprintf(stderr, "lamps: %s\n", why.c_str());
        assert(parse(parse_json(stage_with(lamp, "\"gate-open\"")), o, why) && o[0].switches.at("gate-open") == 1);
        auto errors = [](const std::string& t) {
            std::string all;
            for (const auto& pr : check(parse_json(t), [](const std::string&) { return std::vector<uint8_t>{}; }))
                if (pr.severity == "error") all += pr.message + "\n";
            return all;
        };
        assert(errors(stage_with(lamp, "\"gate-open\"")).find("switch 0") == std::string::npos);
        assert(errors(stage_with(lamp, "0")).find("uses switch 0, which the stage's searchlight turns on") != std::string::npos);
        assert(errors(stage_with("", "0")).find("switch 0") == std::string::npos);
    }
    // a searchlight's beam against the rooms' collision (beam_cut): a face right under the lens cuts it (the lamp's own
    // parapet), the ground the spot lies on doesn't; a mod lamp that catches in a stage gives it the catch events
    {
        GlbCollision c;
        // the ground: a big square at y 0; a parapet ring face: a vertical quad at x 150, from y 2800 to 3200
        c.vertices = {{-5000, 0, -5000}, {5000, 0, -5000}, {5000, 0, 5000}, {-5000, 0, 5000}, {150, 2800, -500}, {150, 2800, 500}, {150, 3200, 500}, {150, 3200, -500}};
        c.triangles = {{0, 1, 2}, {0, 2, 3}, {4, 5, 6}, {4, 6, 7}};
        c.surfaces = {"x", "x", "x", "x"};
        std::map<size_t, GlbCollision> rooms{{0, c}};
        const double cut = beam_cut(rooms, {0, 3000, 0}, {3000, 0, 0});
        assert(cut > 0 && cut < kBeamLensClear);  // about 2.1 m from the lens
        assert(beam_cut(rooms, {0, 3600, 0}, {3000, 0, 0}) < 0);  // a lamp standing above its ring: clear to the ground
        assert(beam_cut(rooms, {-200, 3000, 0}, {-3000, 0, 0}) < 0);  // the other way: nothing in the way
        // a mod lamp of the package that catches in the stage: the stage gets the catch events (search_events)
        std::string t = kValid;
        t.insert(t.rfind('}'), R"(, "actors": [{"id": "lamp", "kind": "mod", "model": "lamp", "stage": "stage:chamber", "room": 0, "position": {"x": 0, "y": 0, "z": 0},
            "searchlight": {"path": [{"x": 0, "y": 0, "z": 0}, {"x": 100, "y": 0, "z": 0}], "caught": {"room": 0, "point": 0}}}])");
        std::vector<Stage> o;
        std::string why;
        if (!parse(parse_json(t), o, why)) fprintf(stderr, "lamp stage: %s\n", why.c_str());
        assert(parse(parse_json(t), o, why) && o[0].id == "chamber" && o[0].search_events && !o[1].search_events);
    }
    // a Bokoblin's or Darknut's death switch: the game reads 0 as none (d_a_bk, d_a_tn), so a switch one sets never gets
    // 0 and a number 0 is Check's error; a mod lamp's stops_on reads its switch (no "nothing reads it" warning), and one
    // that names a switch nothing sets is an error
    {
        auto keep = [](const std::string& sets, const std::string& lamp_switch) {
            std::string t = R"({"stages": [{"id": "keep", "template": "Cave01", "entrance": {"stage": "sea", "room": 34, "point": 1},
              "rooms": [{"room": 0, "ground": "assets/keep.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}],
                "actors": [{"id": "op", "actor": "bokoblin", "position": {"x": 3000, "y": 0, "z": 3000}, "sets": )" + sets + R"(}]}]}])";
            if (!lamp_switch.empty())
                t += R"(, "actors": [{"id": "lamp", "kind": "mod", "model": "lamp", "stage": "stage:keep", "room": 0, "position": {"x": 0, "y": 2000, "z": 0},
                  "searchlight": {"path": [{"x": 0, "y": 0, "z": 0}, {"x": 500, "y": 0, "z": 0}], "stops_on": {"switch": ")" + lamp_switch + R"("}}}])";
            return t + "}";
        };
        std::vector<Stage> o;
        std::string why;
        if (!parse(parse_json(keep("\"lamp-off\"", "")), o, why)) fprintf(stderr, "keep: %s\n", why.c_str());
        assert(parse(parse_json(keep("\"lamp-off\"", "")), o, why) && o[0].switches.at("lamp-off") == 1);  // not 0
        auto msgs = [](const std::string& t) {
            std::string all;
            for (const auto& pr : check(parse_json(t), [](const std::string&) { return std::vector<uint8_t>{}; })) all += pr.severity + ": " + pr.message + "\n";
            return all;
        };
        assert(msgs(keep("0", "")).find("error: bokoblin op sets switch 0, which the game's bokoblin reads as none") != std::string::npos);
        assert(msgs(keep("7", "")).find("reads as none") == std::string::npos);
        // without the lamp: "nothing reads"; with it: read; a lamp naming a switch nothing sets: an error
        assert(msgs(keep("\"lamp-off\"", "")).find("which nothing reads") != std::string::npos);
        assert(parse(parse_json(keep("\"lamp-off\"", "lamp-off")), o, why) && o[0].lamp_stops.size() == 1);
        assert(msgs(keep("\"lamp-off\"", "lamp-off")).find("which nothing reads") == std::string::npos);
        assert(msgs(keep("\"lamp-off\"", "lamp-out")).find("error: mod lamp lamp is put out by switch \"lamp-out\", but nothing in the stage sets it") != std::string::npos);
    }
    // checkpoints: a box in a room where Link standing makes its place where a fall brings him back (the game's restart)
    {
        auto with = [](const std::string& c) {
            std::string t = kValid;
            const std::string anchor = R"("entries": [)";
            t.replace(t.find(anchor), anchor.size(), "\"checkpoints\": [" + c + "], " + anchor);
            return t;
        };
        std::vector<Stage> o;
        std::string why;
        const std::string ok1 = R"({"id": "landing", "room": 1, "position": {"x": -4200, "y": 0, "z": 6000}, "angle": 118})";
        if (!parse(parse_json(with(ok1)), o, why)) fprintf(stderr, "checkpoints: %s\n", why.c_str());
        assert(parse(parse_json(with(ok1)), o, why) && o[0].checkpoints.size() == 1 && o[0].checkpoints[0].room == 1 && o[0].checkpoints[0].size.x == 400 &&
               o[0].checkpoints[0].angle == 118 && inside(o[0].checkpoints[0], -4100, 100, 6150) && !inside(o[0].checkpoints[0], -4100, 500, 6150));
        for (const char* bad : {R"({"id": "x", "room": 9, "position": {"x": 0, "y": 0, "z": 0}})", R"({"id": "x", "room": 0})",
                                R"({"id": "x", "room": 0, "position": {"x": 0, "y": 0, "z": 0}, "size": {"x": 10, "y": 10, "z": 10}})",
                                R"({"id": "x", "room": 0, "position": {"x": 0, "y": 0, "z": 0}, "jump": 1})"})
            assert(!parse(parse_json(with(bad)), o, why));
        assert(!parse(parse_json(with(std::string(ok1) + ", " + ok1)), o, why));  // the same id twice
    }
    // a moving model's switch_move switches are read (no "nothing reads it"), and one nothing sets is an error
    {
        auto keep = [](const std::string& on) {
            return std::string(R"({"stages": [{"id": "court", "template": "Cave01", "entrance": {"stage": "sea", "room": 34, "point": 1},
              "rooms": [{"room": 0, "ground": "assets/court.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}],
                "actors": [{"id": "dial", "actor": "area_switch", "sets": "dial", "position": {"x": 0, "y": 0, "z": 0}}]}]}],
              "actors": [{"id": "bar", "kind": "mod", "model": "bars", "stage": "stage:court", "room": 0, "position": {"x": 0, "y": 0, "z": 500},
                "switch_move": {"switch": ")") + on + R"(", "move": {"x": 0, "y": 700, "z": 0}}}]})";
        };
        auto msgs = [](const std::string& t) {
            std::string all;
            for (const auto& pr : check(parse_json(t), [](const std::string&) { return std::vector<uint8_t>{}; })) all += pr.severity + ": " + pr.message + "\n";
            return all;
        };
        std::vector<Stage> o;
        std::string why;
        assert(parse(parse_json(keep("dial")), o, why) && o[0].model_switches.size() == 1);
        assert(msgs(keep("dial")).find("which nothing reads") == std::string::npos);
        assert(msgs(keep("gate")).find("error: model bar moves on switch \"gate\", but nothing in the stage sets it") != std::string::npos);
    }
    // a stage enemy's health and speed over the game's (enemy_overrides.h); not for the enemies that don't take them
    {
        auto stage = [](const std::string& actor) {
            return std::string(R"({"stages": [{"id": "keep", "template": "Cave01", "entrance": {"stage": "sea", "room": 34, "point": 1},
              "rooms": [{"room": 0, "ground": "assets/a.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}],
                "actors": [)") + actor + "]}]}]}";
        };
        std::vector<Stage> o;
        std::string why;
        if (!parse(parse_json(stage(R"({"id": "boko", "actor": "bokoblin", "health": 40, "speed": 2, "position": {"x": 300, "y": 0, "z": 0}})")), o, why)) fprintf(stderr, "overrides: %s\n", why.c_str());
        assert(parse(parse_json(stage(R"({"id": "boko", "actor": "bokoblin", "health": 40, "speed": 2, "position": {"x": 300, "y": 0, "z": 0}})")), o, why) &&
               o[0].rooms[0].actors[0].overrides.health == 40 && o[0].rooms[0].actors[0].overrides.speed == 2);
        assert(!parse(parse_json(stage(R"({"id": "a", "actor": "armos", "health": 40, "position": {"x": 0, "y": 0, "z": 0}})")), o, why) && why.find("not a armos") != std::string::npos);
        assert(!parse(parse_json(stage(R"({"id": "c", "actor": "chest", "health": 4, "position": {"x": 0, "y": 0, "z": 0}})")), o, why));
        assert(!parse(parse_json(stage(R"({"id": "k", "actor": "keese", "speed": 9, "position": {"x": 0, "y": 0, "z": 0}})")), o, why));
        // the place the game's actor is known by
        enemy_overrides::stage_enemies() = {{"Z6eim2k", 0, {300, 0, 0}, "bokoblin", {40, 2}}};
        assert(enemy_overrides::stage_enemy("Z6eim2k", 0, {301, 50, 1}) && !enemy_overrides::stage_enemy("Z6eim2k", 1, {300, 0, 0}) && !enemy_overrides::stage_enemy("Z6eim2k", 0, {320, 0, 0}));
        enemy_overrides::stage_enemies().clear();
    }
    printf("mod_stages_test: ok\n");
    return 0;
}
