#include <cstring>
// World editor: new_mod (runtime/src/editor/commands.h) through the command layer. A new, empty mod gets
// a package folder of its own in the mods folder (the fake host does what the game's mod manager does:
// writes it with write_package_folder, refuses an existing id), is registered with the session and opened;
// ids are checked, duplicates refused, it saves and exports like any package, and nothing outside its
// folder changes.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "editor/commands.h"

namespace fs = std::filesystem;
using editor::Value;

namespace {
int g_failures = 0;
#define CHECK(x)                                                                    \
    do {                                                                            \
        if (!(x)) {                                                                 \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #x); \
            ++g_failures;                                                           \
        }                                                                           \
    } while (0)

Value json(const char* text) { return mods::json::parse(text); }
bool ok(const Value& r) { return r.get("ok").boolean; }
std::string error_of(const Value& r) { return r.get("error").string(); }

std::string file_text(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
// every file under `root` with its bytes
std::map<std::string, std::string> tree(const fs::path& root) {
    std::map<std::string, std::string> out;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file()) out[it->path().lexically_relative(root).generic_string()] = file_text(it->path());
        else if (it->is_directory()) out[it->path().lexically_relative(root).generic_string() + "/"] = "";
    return out;
}

struct FakeHost : editor::Host {
    std::string mods_dir;
    bool refuse = false;
    int created = 0;
    Value last_manifest;
    std::vector<std::string> applied_mods;
    bool apply_actors(const std::string& mod, const std::vector<story_notebook::ManifestActor>&, const std::vector<std::string>&, std::string& note,
                      std::string&) override {
        applied_mods.push_back(mod);
        note = "";
        return true;
    }
    bool reload_room(std::string&) override { return true; }
    std::vector<std::pair<std::string, std::vector<int>>> stage_rooms() override { return {{"sea", {11}}}; }
    bool warp(const editor::Location&, std::string&) override { return true; }
    editor::Place link() override {
        editor::Place p;
        p.valid = true;
        p.stage = "sea";
        p.room = 11;
        p.position = {0, 1040, -201500};
        return p;
    }
    bool busy(std::string&) override { return false; }
    bool fly(bool, bool, std::string&) override { return true; }
    Value fly_state() override { return Value(); }
    bool set_test_mode(bool, std::string&) override { return true; }
    bool test_mode() override { return false; }
    bool reset_records(const std::string&, const std::vector<editor::Record>&, const std::vector<editor::Record>&, unsigned& erased,
                       std::string&) override {
        erased = 0;
        return true;
    }
    bool test_state(bool, int, const std::string&, const std::vector<editor::Record>&, std::string&) override { return true; }
    bool ground(const editor::WorldPoint&, float& h, std::string&) override { return h = 1040, true; }
    // as the game's mod manager: a new folder in the mods folder, or a refusal
    bool create_package(const Value& manifest, std::string& dir, std::string& why) override {
        if (refuse) return why = "the mod manager refused the new mod: test", false;
        last_manifest = manifest;
        if (!editor::write_package_folder(mods_dir, manifest, dir, why)) return false;
        ++created;
        return true;
    }
};

const char* kOther = R"({
  "format_version": 1, "id": "other", "name": "Someone else's mod", "version": "1.0.0", "game_id": "wwhd", "kind": "content",
  "dependencies": [{"id": "story-notebook", "minimum_version": "0.0.0"}],
  "actors": [{"id": "sign-a", "actor": "sign", "stage": "sea", "room": 11, "position": {"x": 10, "y": 1040, "z": -201500},
              "flag": "sign-a-read", "lines": ["Hello."]}]
})";

void ids_and_names() {
    Value m;
    std::string why;
    CHECK(editor::package_id_valid("my-mod") && editor::package_id_valid("a.b_c-9") && editor::package_id_valid(std::string(64, 'a')));
    for (const char* bad : {"", "My-Mod", ".hidden", "a/b", "a b", "a\\b", "..", "mod!", "\xC3\xA9t\xC3\xA9"}) CHECK(!editor::package_id_valid(bad));
    CHECK(!editor::package_id_valid(std::string(65, 'a')));
    CHECK(!editor::new_package_manifest(json(R"({"id": "story-notebook", "name": "x"})"), m, why) && why.find("Story Notebook") != std::string::npos);
    CHECK(!editor::new_package_manifest(json(R"({"id": "ok", "name": "   "})"), m, why) && why.find("name") != std::string::npos);
    Value long_name;
    long_name["id"] = "ok";
    long_name["name"] = std::string(129, 'n');
    CHECK(!editor::new_package_manifest(long_name, m, why));
    long_name["name"] = "fine";
    long_name["author"] = std::string(257, 'a');
    CHECK(!editor::new_package_manifest(long_name, m, why));
    // the manifest: the current format, a content package with an empty actor list and the notebook dependency
    CHECK(editor::new_package_manifest(json(R"({"id": "my-mod", "name": "My mod", "author": "Me"})"), m, why));
    CHECK(m.get("format_version").number == 1 && m.get("id").string() == "my-mod" && m.get("name").string() == "My mod");
    CHECK(m.get("author").string() == "Me" && m.get("description").type == Value::Null && m.get("version").string() == "0.1.0");
    CHECK(m.get("kind").string() == "content" && m.get("game_id").string() == "wwhd" && m.get("content_dir").type == Value::Null);
    CHECK(m.get("actors").type == Value::Array && m.get("actors").array.empty());
    CHECK(m.get("dependencies").array.size() == 1 && m.get("dependencies").array[0].get("id").string() == "story-notebook");
    CHECK(m.get("experimental").type == Value::Null);
    CHECK(editor::validate_package("my-mod", m, {}, why));
}

void folders(const fs::path& root) {
    std::string dir, why;
    Value m;
    CHECK(editor::new_package_manifest(json(R"({"id": "folder-test", "name": "Folder test"})"), m, why));
    CHECK(!editor::write_package_folder((root / "missing").string(), m, dir, why) && !fs::exists(root / "missing"));
    CHECK(!editor::write_package_folder("", m, dir, why));
    fs::create_directories(root / "f");
    CHECK(editor::write_package_folder((root / "f").string(), m, dir, why));
    CHECK(fs::path(dir) == root / "f" / "folder-test" && fs::is_regular_file(root / "f" / "folder-test" / "manifest.json"));
    CHECK(mods::json::parse(file_text(root / "f" / "folder-test" / "manifest.json")) == m);
    CHECK(tree(root / "f" / "folder-test").size() == 1);  // the manifest only, no temporary file left
    const auto before = tree(root / "f");
    CHECK(!editor::write_package_folder((root / "f").string(), m, dir, why) && why.find("exists") != std::string::npos);
    CHECK(tree(root / "f") == before);
    Value no_id = m;
    no_id["id"] = "../escape";
    CHECK(!editor::write_package_folder((root / "f").string(), no_id, dir, why) && !fs::exists(root / "escape"));
}

void command_layer(const fs::path& root) {
    const fs::path mods = root / "Mods";
    fs::create_directories(mods / "other");
    { std::ofstream(mods / "other" / "manifest.json", std::ios::binary) << kOther; }
    { std::ofstream(mods / "other" / "readme.txt", std::ios::binary) << "keep me"; }
    fs::create_directories(mods / "on-disk");  // a folder the session doesn't know (a disabled package, say)
    { std::ofstream(mods / "on-disk" / "manifest.json", std::ios::binary) << "{}"; }
    { std::ofstream(root / "profiles.json", std::ios::binary) << R"({"active": "Default"})"; }
    const auto before = tree(root);

    FakeHost host;
    host.mods_dir = mods.string();
    editor::Session s(&host);
    s.add_package("other", "Someone else's mod", (mods / "other").string(), json(kOther));
    CHECK(s.open_mod() == "other");
    const Value other_manifest = *s.manifest("other");

    // needs confirm; refused ids and names change nothing
    Value r = s.run("new_mod", json(R"({"id": "my-mod", "name": "My mod"})"));
    CHECK(!ok(r) && error_of(r).find("confirm") != std::string::npos);
    for (const char* bad : {R"({"id": "My Mod", "name": "x", "confirm": true})", R"({"id": ".x", "name": "x", "confirm": true})",
                            R"({"id": "../x", "name": "x", "confirm": true})", R"({"id": "", "name": "x", "confirm": true})",
                            R"({"id": "x", "name": "", "confirm": true})", R"({"id": "x", "confirm": true})",
                            R"({"id": "x", "name": "x", "confirm": true, "kind": "guest"})", R"({"id": 5, "name": "x", "confirm": true})"})
        CHECK(!ok(s.run("new_mod", json(bad))));
    // duplicates: a mod the session has, and a folder in the mods folder
    r = s.run("new_mod", json(R"({"id": "other", "name": "x", "confirm": true})"));
    CHECK(!ok(r) && error_of(r).find("exists") != std::string::npos);
    r = s.run("new_mod", json(R"({"id": "on-disk", "name": "x", "confirm": true})"));
    CHECK(!ok(r) && error_of(r).find("exists") != std::string::npos);
    // the host's refusal: nothing registered
    host.refuse = true;
    r = s.run("new_mod", json(R"({"id": "my-mod", "name": "My mod", "confirm": true})"));
    CHECK(!ok(r) && error_of(r).find("refused") != std::string::npos);
    host.refuse = false;
    CHECK(tree(root) == before && host.created == 0 && s.mods().size() == 1 && s.open_mod() == "other" && s.undo_depth() == 0);
    // without the game
    editor::Session no_game;
    CHECK(!ok(no_game.run("new_mod", json(R"({"id": "my-mod", "name": "My mod", "confirm": true})"))) && no_game.mods().empty());

    // create: registered, opened, its folder written; not an undo step
    r = s.run("new_mod", json(R"({"id": "my-mod", "name": "My mod", "author": "Me", "description": "A test.", "confirm": true})"));
    CHECK(ok(r));
    CHECK(r.get("result").get("mod").string() == "my-mod" && r.get("result").get("open").boolean);
    CHECK(host.created == 1 && s.open_mod() == "my-mod" && s.package_dir("my-mod") == (mods / "my-mod").string());
    CHECK(s.undo_depth() == 0 && !s.dirty("my-mod"));
    CHECK(mods::json::parse(file_text(mods / "my-mod" / "manifest.json")) == *s.manifest("my-mod"));
    CHECK(s.manifest("my-mod")->get("description").string() == "A test.");
    Value list = s.run("list_mods").get("result");
    CHECK(list.array.size() == 2 && list.array[1].get("id").string() == "my-mod" && list.array[1].get("open").boolean &&
          list.array[1].get("actors").number == 0);
    CHECK(ok(s.run("validate")) && s.run("validate").get("result").get("valid").boolean);
    CHECK(ok(s.run("check_package")) && s.run("check_package").get("result").get("problems").array.empty());
    // the same id again
    r = s.run("new_mod", json(R"({"id": "my-mod", "name": "Again", "confirm": true})"));
    CHECK(!ok(r) && host.created == 1);
    // nothing outside the new folder changed
    auto after = tree(root);
    for (const auto& [path, bytes] : before) CHECK(after.count(path) && after.at(path) == bytes);
    for (const auto& [path, bytes] : after) CHECK(before.count(path) || path.rfind("Mods/my-mod/", 0) == 0);
    CHECK(*s.manifest("other") == other_manifest);

    // building in it: an actor (a live update for the new mod), save, export
    r = s.run("add_actor", json(R"({"type": "resident", "id": "greeter", "at": "position", "position": {"x": 0, "y": 1040, "z": -201000},
                                    "stage": "sea", "room": 11, "snap": false, "options": {"resident": "uo2", "lines": ["Welcome!"]}})"));
    CHECK(ok(r));
    CHECK(!host.applied_mods.empty() && host.applied_mods.back() == "my-mod");
    CHECK(s.dirty("my-mod") && s.undo_depth() == 1 && s.manifest("my-mod")->get("actors").array.size() == 1);
    CHECK(!ok(s.run("save_package")));
    r = s.run("save_package", json(R"({"confirm": true})"));
    CHECK(ok(r) && !s.dirty("my-mod"));
    const Value saved = mods::json::parse(file_text(mods / "my-mod" / "manifest.json"));
    CHECK(saved == *s.manifest("my-mod") && saved.get("actors").array[0].get("id").string() == "greeter");
    CHECK(saved.get("actors").array[0].get("actor").string() == "resident");
    r = s.run("export_package", json((R"({"confirm": true, "path": ")" + (root / "export" / "my-mod").generic_string() + R"("})").c_str()));
    CHECK(ok(r));
    CHECK(mods::json::parse(file_text(root / "export" / "my-mod" / "manifest.json")) == saved);
    after = tree(root);
    for (const auto& [path, bytes] : before) CHECK(after.count(path) && after.at(path) == bytes);
    for (const auto& [path, bytes] : after)
        CHECK(before.count(path) || path.rfind("Mods/my-mod/", 0) == 0 || path.rfind("export/", 0) == 0 || path == "export/");
    // undo takes back the actor, never the mod
    CHECK(ok(s.run("undo")) && s.manifest("my-mod")->get("actors").array.empty() && s.mods().size() == 2);
    CHECK(!ok(s.run("undo")));
    // the other mod opens again as before
    CHECK(ok(s.run("open_mod", json(R"({"mod": "other"})"))) && s.open_mod() == "other");
    CHECK(*s.manifest("other") == other_manifest);
}

// a small ground model: a GLB with only its JSON chunk (what the editor reads of it: bounds, UVs, materials)
void write_glb(const fs::path& file) {
    std::string j = R"({"asset": {"version": "2.0"}, "materials": [{"name": "floor"}, {"name": "wall"}],
        "accessors": [{"type": "VEC3", "componentType": 5126, "count": 3, "min": [-500, 0, -500], "max": [500, 400, 500]},
                      {"type": "VEC2", "componentType": 5126, "count": 3}],
        "meshes": [{"name": "room", "primitives": [{"attributes": {"POSITION": 0, "TEXCOORD_0": 1}, "material": 0},
                                                   {"attributes": {"POSITION": 0, "TEXCOORD_0": 1}, "material": 1}]}],
        "nodes": [{"name": "room", "mesh": 0}], "scenes": [{"nodes": [0]}], "scene": 0})";
    while (j.size() % 4) j += ' ';
    std::string b = "glTF";
    auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) b += char(v >> (8 * i) & 0xFF); };
    u32(2);
    u32(uint32_t(20 + j.size()));
    u32(uint32_t(j.size()));
    b += "JSON";
    b += j;
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << b;
}

// a host whose Link can stand in a built mod stage
struct StagesHost : FakeHost {
    editor::Place where, cam;
    editor::Place camera() override { return cam; }
    std::vector<ModStage> built;
    editor::Place link() override { return where; }
    std::vector<ModStage> mod_stages() override { return built; }
};

// the stage commands: a room added before its door is kept (and listed by Check and refused by export until a
// door leads to it); place_in_stage where Link stands and at a position of the stage
void stage_commands(const fs::path& root) {
    const fs::path mods = root / "Mods";
    fs::create_directories(mods);
    StagesHost host;
    host.mods_dir = mods.string();
    host.where.valid = true;
    host.where.stage = "sea", host.where.room = 34, host.where.position = {0, 0, 0};
    editor::Session s(&host);
    Value r = s.run("new_mod", json(R"({"id": "dun", "name": "Dungeon", "stages": true, "confirm": true})"));
    CHECK(ok(r) && s.open_mod() == "dun");
    CHECK(s.manifest("dun")->get("dependencies").array.empty());
    write_glb(mods / "dun" / "assets" / "room.glb");
    CHECK(ok(s.run("add_stage", json(R"({"id": "keep", "ground": "assets/room.glb"})"))));
    r = s.run("add_room", json(R"({"stage": "keep", "ground": "assets/room.glb"})"));
    CHECK(ok(r));
    CHECK(s.manifest("dun")->get("stages").array[0].get("rooms").array.size() == 2);
    // "kit" is a room number or {stage, room} (a parameter of two types); other values are refused
    CHECK(ok(s.run("add_room", json(R"({"stage": "keep", "ground": "assets/room.glb", "kit": {"stage": "Hyroom", "room": 0}})"))));
    CHECK(s.manifest("dun")->get("stages").array[0].get("rooms").array[2].get("kit").get("stage").string() == "Hyroom");
    CHECK(ok(s.run("add_room", json(R"({"stage": "keep", "ground": "assets/room.glb", "kit": 0})"))));
    CHECK(!ok(s.run("add_room", json(R"({"stage": "keep", "ground": "assets/room.glb", "kit": "Hyroom"})"))));
    CHECK(ok(s.run("undo")) && ok(s.run("undo")));
    CHECK(s.manifest("dun")->get("stages").array[0].get("rooms").array.size() == 2);
    // Check lists the room nothing leads to; export refuses it; saving keeps the work
    auto reach_problem = [&] {
        const Value checked = s.run("check_package");
        for (const auto& pr : checked.get("result").get("problems").array)
            if (pr.get("message").string().find("room 1 can't be reached") != std::string::npos) return true;
        return false;
    };
    CHECK(reach_problem());
    // editor gap 3: list_stages lists the stage mid-build with its problem (not one error for all), and get_stage
    // shows every element with its path and the ground's bounds
    {
        CHECK(ok(s.run("add_stage", json(R"({"id": "yard", "ground": "assets/room.glb"})"))));
        const Value listed = s.run("list_stages");
        CHECK(ok(listed) && listed.get("result").get("stages").array.size() == 2);
        bool keep_broken = false, yard_ok = false;
        for (const auto& st : listed.get("result").get("stages").array) {
            if (st.get("id").string() == "keep") keep_broken = !st.get("valid").boolean && st.get("problem").string().find("can't be reached") != std::string::npos;
            if (st.get("id").string() == "yard") yard_ok = st.get("valid").boolean && st.get("rooms").array.size() == 1;
        }
        CHECK(keep_broken && yard_ok);
        const Value got = s.run("get_stage", json(R"({"stage": "keep"})"));
        CHECK(ok(got) && !got.get("result").get("valid").boolean && got.get("result").get("stage").get("id").string() == "keep");
        const auto& rooms = got.get("result").get("rooms").array;
        CHECK(rooms.size() == 2 && rooms[0].get("bounds").get("min").get("x").number == -50000 && rooms[0].get("bounds").get("max").get("y").number == 40000);
        bool spawn_path = false;
        for (const auto& e : got.get("result").get("elements").array) spawn_path |= e.get("path").string() == "rooms/0/spawns/0" && e.get("kind").string() == "spawn";
        CHECK(spawn_path);
        CHECK(!ok(s.run("get_stage", json(R"({"stage": "nowhere"})"))));
        CHECK(ok(s.run("undo")));
    }
    r = s.run("export_package", json((R"({"confirm": true, "path": ")" + (root / "export").generic_string() + R"("})").c_str()));
    CHECK(!ok(r) && error_of(r).find("can't be reached") != std::string::npos && !fs::exists(root / "export"));
    CHECK(ok(s.run("save_package", json(R"({"confirm": true})"))));
    // outside the stage: refused, with the way in
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "chest", "item": "small_key"})"));
    CHECK(!ok(r) && error_of(r).find("go into stage keep") != std::string::npos);
    // in it (room 0, facing +z): a chest 1.5 m ahead, an enemy 3 m ahead, then the key door to room 1
    host.built = {{"dun", "keep", "Zkeep00", {0, 1}}};
    host.where.stage = "Zkeep00", host.where.room = 0, host.where.position = {100, 0, 200}, host.where.angle = 0;
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "door", "to_room": 1, "lock": "small_key"})"));
    CHECK(!ok(r) && error_of(r).find("small key") != std::string::npos);  // no key in the stage yet
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "chest", "item": "small_key"})"));
    CHECK(ok(r));
    const Value& chest = r.get("result").get("added");
    CHECK(chest.get("position").get("x").number == 100 && chest.get("position").get("z").number == 350 && chest.get("angle").number == 180);
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "enemy", "actor": "bokoblin"})"));
    CHECK(ok(r) && r.get("result").get("added").get("position").get("z").number == 500);
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "door", "to_room": 1, "lock": "small_key"})"));
    CHECK(ok(r));
    CHECK(!reach_problem());
    const Value check = s.run("check_stage", json(R"({"stage": "keep"})")).get("result");
    CHECK(check.get("errors").number == 0);
    {  // each room's actor points (room_actor_budget.h): the chest 1 and the Bokoblin 4; the rooms loaded with it
        const auto& use = check.get("room_actors").array;
        CHECK(use.size() == 2 && use[0].get("points").number == 5 && use[0].get("points_max").number == 474 && use[0].get("loaded_points").number == 5 &&
              use[0].get("decorations").number == 0);
        // what the rooms loaded with it take of the game's heaps and tables: a chest (31 KiB, a collision model) and a Bokoblin
        const auto& l = use[0].get("loaded_use");
        CHECK(l.get("actor_heap_kib").number == 97 && l.get("actor_heap_max_kib").number == 8704 && l.get("collision_models").number == 1 &&
              l.get("targets").number == 4 && l.get("bodies_max").number == 240);
    }
    {  // the enemies' groups over MCP: an Armos that sets a switch and is in a group, the game's ALLdie for the group, an
       // earth shutter that waits for it; Check is clean, and refuses a group nothing is in
        Value e = s.run("place_in_stage", json(R"({"stage": "keep", "what": "enemy", "actor": "armos", "id": "w1", "group": "court", "sets": "first-down"})"));
        CHECK(ok(e) && e.get("result").get("added").get("group").string() == "court" && e.get("result").get("added").get("sets").string() == "first-down");
        e = s.run("place_in_stage", json(R"({"stage": "keep", "what": "enemies_dead_switch", "id": "clear", "group": "court", "sets": "court-clear"})"));
        CHECK(ok(e) && e.get("result").get("added").get("actor").string() == "enemies_dead_switch" && e.get("result").get("added").get("group").string() == "court");
        e = s.run("place_in_stage", json(R"({"stage": "keep", "what": "shutter", "variant": "earth", "id": "lane", "opens_when_enemies_dead": "court", "at": "position", "room": 0, "position": {"x": -1200, "y": 0, "z": -600}})"));
        CHECK(ok(e) && e.get("result").get("added").get("opens_when_enemies_dead").string() == "court" && !e.get("result").get("added").object.contains("switch"));
        e = s.run("place_in_stage", json(R"({"stage": "keep", "what": "big_gate", "id": "g1", "switch": "court-clear", "at": "position", "room": 0, "position": {"x": -600, "y": 0, "z": -600}})"));
        CHECK(ok(e));
        e = s.run("place_in_stage", json(R"({"stage": "keep", "what": "big_gate", "id": "g2", "switch": "first-down", "at": "position", "room": 0, "position": {"x": -900, "y": 0, "z": -600}})"));
        CHECK(ok(e));
        const Value c2 = s.run("check_stage", json(R"({"stage": "keep"})")).get("result");
        if (c2.get("errors").number != 0) std::fprintf(stderr, "%s\n", mods::json::dump(c2.get("problems")).c_str());
        CHECK(c2.get("errors").number == 0);
        e = s.run("place_in_stage", json(R"({"stage": "keep", "what": "enemies_dead_switch", "id": "nobody", "group": "keep-guards", "sets": "keep-clear"})"));
        CHECK(ok(e));
        const Value c3 = s.run("check_stage", json(R"({"stage": "keep"})")).get("result");
        CHECK(c3.get("errors").number == 1 && mods::json::dump(c3.get("problems")).find("keep-guards") != std::string::npos);
        CHECK(ok(s.run("undo", json("{}"))));
        CHECK(ok(s.run("undo", json("{}"))) && ok(s.run("undo", json("{}"))) && ok(s.run("undo", json("{}"))) && ok(s.run("undo", json("{}"))) &&
              ok(s.run("undo", json("{}"))));
    }
    // a door spawn (the game's arrival through a door): the room's nearest door, or "door" its index; a locked door
    // stays shut, so only a plain one takes it; the parse puts the spawn in its doorway, facing the room he comes into (the spawn is the other room's)
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "spawn", "start": "door"})"));
    CHECK(!ok(r) && error_of(r).find("plain door") != std::string::npos);  // the key door is the room's only one
    host.where.position = {100, 0, -600};
    CHECK(ok(s.run("place_in_stage", json(R"({"stage": "keep", "what": "door", "to_room": 1})"))));
    host.where.position = {100, 0, -400};
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "spawn", "start": "door", "door": 1})"));
    CHECK(ok(r) && r.get("result").get("added").get("start").string() == "door" && r.get("result").get("added").get("door").number == 1 &&
          r.get("result").get("note").string().find("doorway") != std::string::npos);
    {   // the spawn is room 1's (he comes from there through door 1 into room 0)
        const auto& rooms = s.manifest("dun")->get("stages").array[0].get("rooms").array;
        CHECK(rooms[1].get("spawns").array.back().get("start").string() == "door" && rooms[0].get("spawns").array.back().get("start").string() != "door");
    }
    CHECK(!ok(s.run("place_in_stage", json(R"({"stage": "keep", "what": "spawn", "start": "door", "door": 7})"))));  // no such door
    CHECK(!ok(s.run("place_in_stage", json(R"({"stage": "keep", "what": "spawn", "start": "walk"})"))));
    CHECK(!ok(s.run("place_in_stage", json(R"({"stage": "keep", "what": "spawn", "door": 1})"))));  // door without start door
    CHECK(ok(s.run("undo")) && ok(s.run("undo")));  // the spawn and the plain door
    host.where.position = {100, 0, 200};
    {   // a checkpoint at Link's feet, facing his way: where a fall brings him back
        host.where.angle = 0x4000;  // facing +x
        r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "checkpoint", "id": "landing"})"));
        CHECK(ok(r) && r.get("result").get("added").get("angle").number == 90 && r.get("result").get("added").get("size").get("x").number == 400 &&
              s.manifest("dun")->get("stages").array[0].get("checkpoints").array.size() == 1);
        CHECK(ok(s.run("undo")));
        host.where.angle = 0;
    }
    {   // the acceptance test's small gaps: a door of one room (a keep's way in with its grille) from place_in_stage; a
        // searchlight at an exact position stays there; set_stage_field starts a list the stage hasn't got; check_package
        // fails while check_stage has an error
        r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "door", "to_room": 0, "lock": "shutter", "switch": "keep-open", "at": "position", "room": 0, "position": {"x": 800, "y": 0, "z": -900}})"));
        CHECK(ok(r) && r.get("result").get("added").get("rooms").array.size() == 1 && r.get("result").get("added").get("rooms").array[0].number == 0);
        CHECK(ok(s.run("undo")));
        r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "enemy", "actor": "searchlight", "id": "lamp", "caught": {"room": 0, "point": 0}, "at": "position", "room": 0, "position": {"x": 0, "y": 3100, "z": 0}})"));
        CHECK(ok(r) && r.get("result").get("added").get("position").get("y").number == 3100);
        CHECK(ok(s.run("undo")));
        CHECK(!s.manifest("dun")->get("stages").array[0].object.contains("warps"));
        r = s.run("set_stage_field", json(R"({"stage": "keep", "field": "warps/0", "value": {"id": "home", "room": 0, "position": {"x": 0, "y": 0, "z": 0}, "size": {"x": 200, "y": 200, "z": 200}, "to": {"stage": "sea", "room": 44, "point": 0}}})"));
        if (!ok(r)) std::fprintf(stderr, "  warps/0: %s\n", error_of(r).c_str());
        CHECK(ok(r) && s.manifest("dun")->get("stages").array[0].get("warps").array.size() == 1);
        CHECK(ok(s.run("undo")) && !s.manifest("dun")->get("stages").array[0].object.contains("warps"));
        CHECK(!ok(s.run("set_stage_field", json(R"({"stage": "keep", "field": "warps/1", "value": {"id": "home"}})"))));  // only from the first
        CHECK(!ok(s.run("set_stage_field", json(R"({"stage": "keep", "field": "warps/0", "value": null})"))));          // nothing to remove
        // a material's collision attributes ("surfaces"): set on a material, listed by list_stages, wrong values refused
        r = s.run("set_stage_field", json(R"({"stage": "keep", "field": "rooms/0/surfaces/roof", "value": {"wall": "no_grab", "pass": ["camera"]}})"));
        if (!ok(r)) std::fprintf(stderr, "  surfaces: %s\n", error_of(r).c_str());
        CHECK(ok(r));
        {
            const Value ls = s.run("list_stages").get("result");
            bool seen = false;
            for (const auto& st : ls.get("stages").array)
                if (st.get("id").string() == "keep") seen = st.get("rooms").array[0].get("surfaces").get("roof").get("wall").string() == "no_grab";
            CHECK(seen);
        }
        CHECK(!ok(s.run("set_stage_field", json(R"({"stage": "keep", "field": "rooms/0/surfaces/roof", "value": {"wall": "sticky"}})"))));
        CHECK(ok(s.run("undo")) && !s.manifest("dun")->get("stages").array[0].get("rooms").array[0].object.contains("surfaces"));
        // an Armos that waits for a switch nothing sets: check_stage's error, and check_package is not valid
        r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "enemy", "actor": "armos", "wakes_on_switch": "nobody-sets-me"})"));
        CHECK(ok(r));
        const Value cs = s.run("check_stage", json(R"({"stage": "keep"})")).get("result"), cp = s.run("check_package").get("result");
        CHECK(cs.get("errors").number >= 1 && !cp.get("valid").boolean && mods::json::dump(cp.get("problems")).find("nobody-sets-me") != std::string::npos);
        CHECK(ok(s.run("undo")) && s.run("check_package").get("result").get("valid").boolean);
    }
    // the game's lava floor at Link's feet, turned his way, with its size (default 10 m square), and the heat haze;
    // its size changes with set_stage_field (the picture's corner handle and the Stages panel use it); one undo step each
    host.where.angle = 0x4000;  // facing +x
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "lava", "size": {"x": 2000, "z": 1200}})"));
    CHECK(ok(r));
    {
        const Value& lava = r.get("result").get("added");
        CHECK(lava.get("actor").string() == "lava" && lava.get("id").string() == "lava" && lava.get("size").get("x").number == 2000 &&
              lava.get("size").get("z").number == 1200 && lava.get("angle").number == 90 && lava.get("position").get("x").number == 100 &&
              lava.get("position").get("z").number == 200);
    }
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "lava"})"));
    CHECK(ok(r) && r.get("result").get("added").get("id").string() != "lava" && r.get("result").get("added").get("size").get("x").number == 1000);
    CHECK(ok(s.run("undo")));
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "lava", "size": {"x": 50, "z": 1200}})"));
    CHECK(!ok(r) && error_of(r).find("lava's size") != std::string::npos);
    // a crystal switch with its camera shot (docs/mod-stages.md "A crystal switch's camera shot"): the fields go in as given
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "crystal_switch", "sets": "vault", "seconds": 6,
        "camera": {"position": {"x": 0, "y": 300, "z": 0}, "target": {"x": 500, "y": 0, "z": 500}, "seconds": 2}})"));
    CHECK(ok(r) && r.get("result").get("added").get("camera").get("seconds").number == 2);
    CHECK(ok(s.run("undo")));
    // the Earth Temple's arena shutter: no switch, it opens when the room's enemies are defeated (the Bokoblin above);
    // without either it is refused; undone again so the rest of the test sees the room as before
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "shutter", "variant": "tower"})"));
    CHECK(!ok(r) && error_of(r).find("opens_when_enemies_dead") != std::string::npos);
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "shutter", "variant": "earth", "opens_when_enemies_dead": true, "switch": "ignored",
        "at": "position", "room": 0, "position": {"x": 1500, "y": 0, "z": -1500}})"));
    CHECK(ok(r) && r.get("result").get("added").get("opens_when_enemies_dead").boolean && !r.get("result").get("added").object.contains("switch"));
    {
        const Value c = s.run("check_stage", json(R"({"stage": "keep"})")).get("result");
        if (c.get("errors").number != 0) std::fprintf(stderr, "  %s\n", mods::json::dump(c).c_str());
        CHECK(c.get("errors").number == 0);
    }
    CHECK(ok(s.run("undo")));
    // the Forsaken Fortress's searchlight: 25 m above Link, catching him as the fortress does ("caught": a spawn of the
    // stage), its spot sweeping a closed path; Check takes it; undone again
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "enemy", "actor": "searchlight", "caught": {"room": 0, "point": 0}, "path_closed": true,
        "path_points": [{"x": 0, "y": 0, "z": 0}, {"x": 600, "y": 0, "z": 0}, {"x": 600, "y": 0, "z": 600}]})"));
    if (!ok(r)) std::fprintf(stderr, "  searchlight: %s\n", error_of(r).c_str());
    CHECK(ok(r));
    {
        const Value& a = r.get("result").get("added");
        CHECK(a.get("actor").string() == "searchlight" && a.get("caught").get("point").number == 0 && a.get("path_closed").boolean &&
              a.get("path").array.size() == 3 && a.get("position").get("y").number == 2500);
        const Value c = s.run("check_stage", json(R"({"stage": "keep"})")).get("result");
        if (c.get("errors").number != 0) std::fprintf(stderr, "  %s\n", mods::json::dump(c).c_str());
        CHECK(c.get("errors").number == 0);
    }
    CHECK(ok(s.run("undo")));
    // a searchlight (placed at the exact position) worked by a bokoblin of its room within 6 m ("operator": the game's searchlight Bokoblin); one too far
    // or of another kind is refused with the reason
    CHECK(ok(s.run("place_in_stage", json(R"({"stage": "keep", "what": "enemy", "actor": "bokoblin", "id": "keeper", "at": "position", "room": 0, "position": {"x": 300, "y": 0, "z": 0}, "path_points": [{"x": 300, "y": 0, "z": 0}, {"x": 300, "y": 0, "z": 600}]})"))));
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "enemy", "actor": "searchlight", "id": "lamp", "at": "position", "room": 0, "position": {"x": 0, "y": 300, "z": 0}, "sets": 5, "operator": "keeper"})"));
    if (!ok(r)) std::fprintf(stderr, "  operator: %s\n", error_of(r).c_str());
    CHECK(ok(r) && r.get("result").get("added").get("operator").string() == "keeper");
    {
        const Value c = s.run("check_stage", json(R"({"stage": "keep"})")).get("result");
        if (c.get("errors").number != 0) std::fprintf(stderr, "  %s\n", mods::json::dump(c).c_str());
        CHECK(c.get("errors").number == 0);
    }
    CHECK(ok(s.run("undo")));
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "enemy", "actor": "searchlight", "id": "lamp", "at": "position", "room": 0, "position": {"x": 2000, "y": 300, "z": 0}, "sets": 5, "operator": "keeper"})"));
    CHECK(!ok(r) && error_of(r).find("600 units") != std::string::npos);
    CHECK(ok(s.run("undo")));
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "crystal_switch", "camera": {"position": {"x": 0, "y": 300, "z": 0}, "target": {"x": 500, "y": 0, "z": 500}}})"));
    CHECK(!ok(r) && error_of(r).find("needs \"sets\"") != std::string::npos);  // nothing to show
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "heat_shimmer"})"));
    CHECK(ok(r) && r.get("result").get("added").get("actor").string() == "heat_shimmer" && r.get("result").get("added").get("size").type == Value::Null);
    {
        const auto& acts = s.manifest("dun")->get("stages").array[0].get("rooms").array[0].get("actors").array;
        CHECK(acts.size() == 4 && acts[2].get("actor").string() == "lava" && acts[3].get("actor").string() == "heat_shimmer");
    }
    r = s.run("set_stage_field", json(R"({"stage": "keep", "field": "rooms/0/actors/2/size", "value": {"x": 3000, "z": 800}})"));
    CHECK(ok(r) && s.manifest("dun")->get("stages").array[0].get("rooms").array[0].get("actors").array[2].get("size").get("x").number == 3000);
    // a size the stage can't have is refused (the manifest's own check)
    r = s.run("set_stage_field", json(R"({"stage": "keep", "field": "rooms/0/actors/2/size", "value": {"x": 30000, "z": 800}})"));
    CHECK(!ok(r) && s.manifest("dun")->get("stages").array[0].get("rooms").array[0].get("actors").array[2].get("size").get("x").number == 3000);
    CHECK(ok(s.run("undo")) && s.manifest("dun")->get("stages").array[0].get("rooms").array[0].get("actors").array[2].get("size").get("x").number == 2000);
    CHECK(ok(s.run("redo")) && s.manifest("dun")->get("stages").array[0].get("rooms").array[0].get("actors").array[2].get("size").get("x").number == 3000);
    host.where.angle = 0;
    // at = position, in a room of the stage while Link is elsewhere
    host.where.stage = "sea", host.where.room = 34;
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "pot", "at": "position", "room": 1, "position": {"x": 10, "y": 0, "z": 10}, "drops": "random"})"));
    CHECK(ok(r) && r.get("result").get("added").get("drops").string() == "random");
    const Value& keep = s.manifest("dun")->get("stages").array[0];
    CHECK(keep.get("rooms").array[1].get("actors").array.size() == 1 && keep.get("rooms").array[0].get("actors").array.size() == 4);
    CHECK(keep.get("doors").array.size() == 1);
    // one undo step each
    CHECK(ok(s.run("undo")) && s.manifest("dun")->get("stages").array[0].get("rooms").array[1].get("actors").array.empty());
    // an updraft entry where Link stands in a game room (a column of wind), and a warp that waits for a chest
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "entry", "style": "updraft", "height": 1200})"));
    CHECK(ok(r) && r.get("result").get("added").get("style").string() == "updraft" && r.get("result").get("added").get("size").get("y").number == 800);
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "warp", "at": "position", "room": 0, "position": {"x": 0, "y": 0, "z": 0}, "after": "nothing"})"));
    CHECK(!ok(r) && error_of(r).find("names a chest") != std::string::npos);
    // the Rime Observatory's enemies (docs/mod-stages.md "Enemies"): an Armos with its own fields, a Star Gyre (a
    // guest mod's variant), the game's own switches in list_stages; a field of another kind is refused
    host.where.stage = "Zkeep00", host.where.room = 0, host.where.position = {100, 0, 200}, host.where.angle = 0;
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "enemy", "actor": "armos", "id": "am1", "wake_radius": 8, "wakes_on_switch": "r8-wake"})"));
    CHECK(ok(r) && r.get("result").get("added").get("wakes_on_switch").string() == "r8-wake");
    {  // nothing sets the switch it sleeps until: Check says so
        bool unset = false;
        const Value checked = s.run("check_stage", json(R"({"stage": "keep"})"));
        for (const auto& pr : checked.get("result").get("problems").array)
            unset |= pr.get("severity").string() == "error" && pr.get("message").string().find("r8-wake") != std::string::npos;
        CHECK(unset);
    }
    CHECK(ok(s.run("undo")));
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "enemy", "actor": "armos", "id": "am1", "wake_radius": 8})"));
    CHECK(ok(r) && r.get("result").get("added").get("wake_radius").number == 8 && r.get("result").get("added").get("actor").string() == "armos");
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "enemy", "actor": "peahat", "variant": "star_gyre", "id": "gy1", "leash_m": 6})"));
    CHECK(ok(r) && r.get("result").get("added").get("leash_m").number == 6);
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "enemy", "actor": "wizzrobe", "variant": "astromancer", "id": "wz1",
                                         "path_points": [{"x": 0, "y": 0, "z": 0}, {"x": 300, "y": 0, "z": 0}]})"));
    CHECK(ok(r) && r.get("result").get("added").get("path").array.size() == 2);  // the manifest's "path"
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "enemy", "actor": "peahat", "id": "ph1", "leash_m": 6})"));
    CHECK(!ok(r) && error_of(r).find("star_gyre") != std::string::npos);
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "enemy", "actor": "chuchu", "variant": "frost", "id": "c9"})"));
    CHECK(!ok(r) && error_of(r).find("rime") != std::string::npos);
    r = s.run("list_stages");
    CHECK(ok(r));
    {
        const Value& keep_listed = r.get("result").get("stages").array[0];
        const auto& gsw = keep_listed.get("game_switches").array;
        CHECK(gsw.size() == 1 && gsw[0].get("switch").number == 127 && gsw[0].get("field").string() == "doors/0" &&
              gsw[0].get("what").string().find("small-key door") != std::string::npos);
    }
    // an uppercase id: the message names the rule
    r = s.run("set_stage_field", json(R"({"stage": "keep", "field": "rooms/0/actors/5/id", "value": "GY1"})"));
    CHECK(!ok(r) && error_of(r).find("uppercase letters aren't allowed") != std::string::npos);
    // add_stage's kit: a room number of the template, or {stage, room} of any stage (as add_room)
    CHECK(ok(s.run("add_stage", json(R"({"id": "ice", "ground": "assets/room.glb", "template": "Siren", "kit": {"stage": "MiniHyo", "room": 0}})"))));
    {
        const Value& ice = s.manifest("dun")->get("stages").array.back();
        CHECK(ice.get("id").string() == "ice" && ice.get("rooms").array[0].get("kit").get("stage").string() == "MiniHyo");
    }
    CHECK(ok(s.run("add_stage", json(R"({"id": "ice2", "ground": "assets/room.glb", "kit": 3})"))));
    CHECK(s.manifest("dun")->get("stages").array.back().get("rooms").array[0].get("kit").number == 3);
    CHECK(!ok(s.run("add_stage", json(R"({"id": "ice3", "ground": "assets/room.glb", "kit": "MiniHyo"})"))));
    // the fortress's searchlight catch events in the stage's list (wwhd_search_find): set_stage_field search_events
    CHECK(ok(s.run("set_stage_field", json(R"({"stage": "keep", "field": "search_events", "value": true})"))) &&
          s.manifest("dun")->get("stages").array[0].get("search_events").boolean);
    CHECK(!ok(s.run("set_stage_field", json(R"({"stage": "keep", "field": "search_events", "value": "yes"})"))));
    CHECK(ok(s.run("set_stage_field", json(R"({"stage": "keep", "field": "search_events", "value": null})"))));
}

// editor gap 3: a ground's bounds with its node's transform and positions read from the BIN chunk (no min / max)
void ground_bounds(const fs::path& root) {
    const fs::path mods = root / "Mods";
    fs::create_directories(mods);
    StagesHost host;
    host.mods_dir = mods.string();
    editor::Session s(&host);
    CHECK(ok(s.run("new_mod", json(R"({"id": "isle", "name": "Isle", "stages": true, "confirm": true})"))));
    // two triangles' corners (-2..3, 0..1, -4..5 m), the node moved by (10, 1, 0) m and scaled 2: x 6..16, y 1..3, z -8..10 m
    std::string j = R"({"asset": {"version": "2.0"}, "materials": [{"name": "floor"}],
        "buffers": [{"byteLength": 36}], "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 36}],
        "accessors": [{"bufferView": 0, "type": "VEC3", "componentType": 5126, "count": 3}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "material": 0}]}],
        "nodes": [{"name": "ground", "mesh": 0, "translation": [10, 1, 0], "scale": [2, 2, 2]}], "scenes": [{"nodes": [0]}], "scene": 0})";
    while (j.size() % 4) j += ' ';
    const float pos[9] = {-2, 0, -4, 3, 1, 5, 0, 0, 0};
    std::string b = "glTF";
    auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) b += char(v >> (8 * i) & 0xFF); };
    u32(2);
    u32(uint32_t(20 + j.size() + 8 + 36));
    u32(uint32_t(j.size()));
    b += "JSON";
    b += j;
    u32(36);
    b += std::string("BIN\0", 4);
    b.append(reinterpret_cast<const char*>(pos), 36);
    fs::create_directories(mods / "isle" / "assets");
    std::ofstream(mods / "isle" / "assets" / "ground.glb", std::ios::binary) << b;
    const Value added = s.run("add_stage", json(R"({"id": "isle", "ground": "assets/ground.glb"})"));
    CHECK(ok(added) && added.get("result").get("spawn_note").string().find("unknown") == std::string::npos);
    const Value got = s.run("get_stage", json(R"({"stage": "isle"})"));
    const Value& bounds = got.get("result").get("rooms").array[0].get("bounds");
    CHECK(ok(got) && bounds.get("min").get("x").number == 600 && bounds.get("max").get("x").number == 1600);
    CHECK(bounds.get("min").get("y").number == 100 && bounds.get("max").get("y").number == 300);
    CHECK(bounds.get("min").get("z").number == -800 && bounds.get("max").get("z").number == 1000);
    // the default spawn: the middle of the bounds on its lowest point
    const Value& spawn = s.manifest("isle")->get("stages").array[0].get("rooms").array[0].get("spawns").array[0].get("position");
    CHECK(spawn.get("x").number == 1100 && spawn.get("y").number == 100 && spawn.get("z").number == 100);
}

// editor MCP gap 5: at = position is exact, "angle" sets the facing, and an actor in an own mod stage is stored as
// "stage:<id>" (its game name is a hash another mod's stage can push aside)
void placement(const fs::path& root) {
    const fs::path mods = root / "Mods";
    fs::create_directories(mods);
    StagesHost host;
    host.mods_dir = mods.string();
    host.where.valid = true;
    host.where.stage = "sea", host.where.room = 34, host.where.position = {0, 0, 0}, host.where.angle = 16384;  // facing +x
    editor::Session s(&host);
    CHECK(ok(s.run("new_mod", json(R"({"id": "pl", "name": "Placement", "stages": true, "confirm": true})"))));
    write_glb(mods / "pl" / "assets" / "room.glb");
    CHECK(ok(s.run("add_stage", json(R"({"id": "keep", "ground": "assets/room.glb"})"))));
    CHECK(ok(s.run("add_room", json(R"({"stage": "keep", "ground": "assets/room.glb"})"))));
    // exact: the enemy, the chest and the shutter stand where they are given
    Value r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "enemy", "actor": "bokoblin", "at": "position", "room": 0, "position": {"x": 100, "y": 0, "z": -400}, "id": "guard", "angle": 90})"));
    CHECK(ok(r) && r.get("result").get("added").get("position").get("z").number == -400 && r.get("result").get("added").get("position").get("x").number == 100);
    CHECK(r.get("result").get("added").get("angle").number == 90);
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "chest", "at": "position", "room": 0, "position": {"x": -300, "y": 0, "z": 200}, "item": "small_key", "id": "kc"})"));
    CHECK(ok(r) && r.get("result").get("added").get("position").get("x").number == -300 && r.get("result").get("added").get("position").get("z").number == 200);
    CHECK(ok(s.run("place_in_stage", json(R"({"stage": "keep", "what": "crystal_switch", "at": "position", "room": 0, "position": {"x": 0, "y": 0, "z": 0}, "id": "cs", "sets": "open"})"))));
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "shutter", "at": "position", "room": 0, "position": {"x": 0, "y": 0, "z": -200}, "id": "gate", "switch": "open", "angle": 180})"));
    CHECK(ok(r) && r.get("result").get("added").get("position").get("z").number == -200 && r.get("result").get("added").get("angle").number == 180);
    // a door: its own angle; without one at a position it faces as Link does, and the answer says so
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "door", "at": "position", "room": 0, "position": {"x": 0, "y": 0, "z": 450}, "to_room": 1, "angle": 180})"));
    CHECK(ok(r) && r.get("result").get("added").get("angle").number == 180 && r.get("result").get("angle_note").type == Value::Null);
    CHECK(ok(s.run("undo")));
    r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "door", "at": "position", "room": 0, "position": {"x": 0, "y": 0, "z": 450}, "to_room": 1})"));
    CHECK(ok(r) && r.get("result").get("added").get("angle").number == 90 && !r.get("result").get("angle_note").string().empty());
    // an own stage, built as "Zabc123": add_actor takes "stage:pl/keep", "stage:keep", "keep" or its game name, and stores "stage:keep"
    host.built = {{"pl", "keep", "Zabc123", {0, 1}}};
    for (const char* form : {"stage:pl/keep", "stage:keep", "keep", "Zabc123"}) {
        const std::string id = std::string("sign-") + std::to_string(std::strlen(form));
        r = s.run("add_actor", json(("{\"type\": \"sign\", \"id\": \"" + id + "\", \"at\": \"position\", \"stage\": \"" + form + "\", \"room\": 0, \"position\": {\"x\": 10, \"y\": 0, \"z\": 10}}").c_str()));
        CHECK(ok(r));
        const Value* a = nullptr;
        for (const auto& v : s.manifest("pl")->get("actors").array) if (v.get("id").string() == id) a = &v;
        CHECK(a && a->get("stage").string() == "stage:keep");
    }
    // Link standing in it: the same
    host.where.stage = "Zabc123", host.where.room = 0;
    CHECK(ok(s.run("add_actor", json(R"({"type": "sign", "id": "sign-at-link"})"))));
    bool stored = false, listed = false;
    for (const auto& v : s.manifest("pl")->get("actors").array) stored |= v.get("id").string() == "sign-at-link" && v.get("stage").string() == "stage:keep";
    const Value list = s.run("list_actors");
    for (const auto& v : list.get("result").array) listed |= v.get("id").string() == "sign-at-link" && v.get("game_stage").string() == "Zabc123";
    CHECK(stored && listed);
    // a room path and a scene's room trigger placed in the stage are stored the same way
    CHECK(ok(s.run("add_path", json(R"({"id": "beat", "at": "position", "stage": "stage:pl/keep", "room": 0, "position": {"x": 0, "y": 0, "z": 0}})"))));
    CHECK(ok(s.run("add_scene", json(R"({"id": "enter"})"))));
    CHECK(ok(s.run("set_scene_trigger", json(R"({"scene": "enter", "type": "room", "stage": "Zabc123", "room": 0})"))));
    {
        const Value& m = *s.manifest("pl");
        CHECK(m.get("paths").array[0].get("stage").string() == "stage:keep");
        CHECK(m.get("scenes").array[0].get("trigger").get("stage").string() == "stage:keep");
    }
    // on another computer (or after another mod took "Zabc123") the stage is built as "Zdef456": what the package stores
    // still names it, and the editor's game-side lists follow the new name
    host.built = {{"other", "yard", "Zabc123", {0}}, {"pl", "keep", "Zdef456", {0, 1}}};
    {
        const Value list2 = s.run("list_actors");
        bool follows = false;
        for (const auto& v : list2.get("result").array) follows |= v.get("id").string() == "sign-at-link" && v.get("game_stage").string() == "Zdef456";
        CHECK(follows);
        const Value locs = s.run("list_locations");
        bool warps = false;
        for (const auto& l : locs.get("result").array) warps |= l.get("id").string() == "actor:pl:sign-at-link" && l.get("stage").string() == "Zdef456";
        CHECK(warps);
        // a change made there stores "stage:keep" again, never "Zdef456"
        CHECK(ok(s.run("add_actor", json(R"({"type": "sign", "id": "sign-there", "at": "position", "stage": "Zdef456", "room": 0, "position": {"x": 0, "y": 0, "z": 0}})"))));
        for (const auto& v : s.manifest("pl")->get("actors").array) if (v.get("id").string() == "sign-there") CHECK(v.get("stage").string() == "stage:keep");
    }
    // at Link while the fly camera is far away: placed at Link, and the answer says so (editor MCP gap 10)
    {
        host.cam.valid = true, host.cam.stage = "sea", host.cam.room = 34, host.cam.position = {5000, 0, 0};
        host.where.stage = "sea", host.where.room = 34, host.where.position = {0, 0, 0};
        const Value far = s.run("add_actor", json(R"({"type": "sign", "id": "sign-far"})"));
        CHECK(ok(far) && far.get("result").get("actor").get("position").get("x").number == 0 &&
              far.get("result").get("camera_note").string().find("50 m from the fly camera") != std::string::npos);
        host.cam.position = {500, 0, 0};
        const Value near = s.run("add_actor", json(R"({"type": "sign", "id": "sign-near"})"));
        CHECK(ok(near) && near.get("result").get("camera_note").type == Value::Null);
        host.cam.valid = false;
    }
    // a game stage stays as it is
    host.where.stage = "sea", host.where.room = 34;
    CHECK(ok(s.run("add_actor", json(R"({"type": "sign", "id": "sign-sea"})"))));
    for (const auto& v : s.manifest("pl")->get("actors").array) if (v.get("id").string() == "sign-sea") CHECK(v.get("stage").string() == "sea");
}

// editor MCP gap 7: the scene commands take "scene" as the step commands do ("id" still works); a choice's "text"
void param_aliases(const fs::path& root) {
    const fs::path mods = root / "Mods";
    fs::create_directories(mods);
    FakeHost host;
    host.mods_dir = mods.string();
    editor::Session s(&host);
    CHECK(ok(s.run("new_mod", json(R"({"id": "al", "name": "Aliases", "confirm": true})"))));
    CHECK(ok(s.run("add_scene", json(R"({"scene": "intro"})"))));
    CHECK(ok(s.run("get_scene", json(R"({"scene": "intro"})"))) && ok(s.run("get_scene", json(R"({"id": "intro"})"))));
    Value r = s.run("get_scene", json(R"({})"));
    CHECK(!ok(r) && error_of(r).find("\"scene\"") != std::string::npos);
    CHECK(ok(s.run("add_scene_step", json(R"({"scene": "intro", "type": "choice"})"))));
    CHECK(ok(s.run("set_scene_choice", json(R"({"scene": "intro", "step": "choice", "option": 1, "text": "Yes please"})"))));
    r = s.run("get_scene", json(R"({"scene": "intro"})"));
    bool labelled = false;
    for (const auto& st : r.get("result").get("steps").array)
        if (st.get("id").string() == "choice") labelled = st.get("options").array[0].get("text").string() == "Yes please";
    CHECK(labelled);
    CHECK(ok(s.run("duplicate_scene", json(R"({"scene": "intro", "new_id": "intro-2"})"))));
    CHECK(ok(s.run("set_scene", json(R"({"scene": "intro-2", "property": "trigger", "value": null})"))));
    // the command's own name wins when both are given
    CHECK(ok(s.run("get_scene", json(R"({"id": "intro", "scene": "nothing"})"))));
}

// editor MCP gap 4: a batch of changes checked together at the end
void batches(const fs::path& root) {
    const fs::path mods = root / "Mods";
    fs::create_directories(mods);
    StagesHost host;
    host.mods_dir = mods.string();
    host.where.valid = true;
    host.where.stage = "sea", host.where.room = 34, host.where.position = {0, 0, 0};
    editor::Session s(&host);
    CHECK(ok(s.run("new_mod", json(R"({"id": "bat", "name": "Batch", "stages": true, "confirm": true})"))));
    write_glb(mods / "bat" / "assets" / "room.glb");
    CHECK(ok(s.run("add_stage", json(R"({"id": "keep", "ground": "assets/room.glb"})"))));
    CHECK(ok(s.run("add_room", json(R"({"stage": "keep", "ground": "assets/room.glb"})"))));
    // on its own, the key door is refused until its key chest exists; in a batch, door first, then the chest
    Value r = s.run("place_in_stage", json(R"({"stage": "keep", "what": "door", "at": "position", "room": 0, "position": {"x": 0, "y": 0, "z": 400}, "to_room": 1, "lock": "small_key"})"));
    CHECK(!ok(r) && error_of(r).find("small key in a chest") != std::string::npos);
    const size_t undo_before = s.undo_depth();
    r = s.run("batch", json(R"({"commands": [
        {"command": "place_in_stage", "params": {"stage": "keep", "what": "door", "at": "position", "room": 0, "position": {"x": 0, "y": 0, "z": 400}, "to_room": 1, "lock": "small_key"}},
        {"command": "place_in_stage", "params": {"stage": "keep", "what": "chest", "at": "position", "room": 0, "position": {"x": 200, "y": 0, "z": 0}, "item": "small_key", "id": "key-chest"}}]})"));
    CHECK(ok(r) && r.get("result").get("count").number == 2 && s.undo_depth() == undo_before + 1);
    CHECK(s.manifest("bat")->get("stages").array[0].get("doors").array.size() == 1);
    const Value before = *s.manifest("bat");
    // a failing command stops it: which one, and nothing kept
    r = s.run("batch", json(R"({"commands": [
        {"command": "place_in_stage", "params": {"stage": "keep", "what": "chest", "at": "position", "room": 0, "position": {"x": 0, "y": 0, "z": 0}, "item": "small_key", "id": "c2"}},
        {"command": "set_stage_field", "params": {"stage": "nowhere", "field": "map", "value": null}}]})"));
    CHECK(!ok(r) && error_of(r).rfind("commands[1] (set_stage_field)", 0) == 0 && *s.manifest("bat") == before);
    // what can't be in a batch: confirmations, files, another mod, a batch
    CHECK(!ok(s.run("batch", json(R"({"commands": [{"command": "save_package", "params": {"confirm": true}}]})"))));
    CHECK(!ok(s.run("batch", json(R"({"commands": [{"command": "import_ground", "params": {"file": "/tmp/x.glb"}}]})"))));
    CHECK(!ok(s.run("batch", json(R"({"commands": [{"command": "batch", "params": {"commands": []}}]})"))));
    CHECK(!ok(s.run("batch", json(R"({"commands": [{"command": "add_scene", "params": {"mod": "other"}}]})"))));
    CHECK(!ok(s.run("batch", json(R"({"commands": []})"))));
    // one undo takes the whole batch back
    const size_t depth = s.undo_depth();
    CHECK(ok(s.run("undo")) && s.undo_depth() == depth - 1);
    // a scene: a shared fade-out after a choice's two branches; on its own the step can't be reached yet (the error names
    // it), in a batch with the branches pointed at it it can
    CHECK(ok(s.run("add_scene", json(R"({"id": "talk"})"))));
    CHECK(ok(s.run("add_scene_step", json(R"({"scene": "talk", "type": "choice"})"))));
    CHECK(ok(s.run("edit_scene_step", json(R"({"scene": "talk", "step": "choice-b", "fields": {"next": "choice-after"}})"))));
    r = s.run("add_scene_step", json(R"({"scene": "talk", "type": "fade", "fields": {"id": "outro", "direction": "out"}})"));
    CHECK(!ok(r) && error_of(r).find("(outro) can't be reached") != std::string::npos);
    // the same step alone in a batch: the result breaks the rule, the rule's message, nothing kept
    const Value scene_before = *s.manifest("bat");
    r = s.run("batch", json(R"({"commands": [{"command": "add_scene_step", "params": {"scene": "talk", "type": "fade", "fields": {"id": "outro", "direction": "out"}}}]})"));
    CHECK(!ok(r) && error_of(r).find("doesn't pass the package rules") != std::string::npos && error_of(r).find("(outro) can't be reached") != std::string::npos);
    CHECK(*s.manifest("bat") == scene_before);
    r = s.run("batch", json(R"({"commands": [
        {"command": "add_scene_step", "params": {"scene": "talk", "type": "fade", "fields": {"id": "outro", "direction": "out"}}},
        {"command": "edit_scene_step", "params": {"scene": "talk", "step": "choice-a", "fields": {"next": "outro"}}},
        {"command": "edit_scene_step", "params": {"scene": "talk", "step": "choice-b", "fields": {"next": "outro"}}}]})"));
    CHECK(ok(r));
}
}  // namespace

int main() {
    const fs::path root = fs::temp_directory_path() / ("wwhd-editor-new-mod-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);
    ids_and_names();
    folders(root / "folders");
    command_layer(root / "manager");
    stage_commands(root / "stages");
    ground_bounds(root / "bounds");
    placement(root / "placement");
    param_aliases(root / "aliases");
    batches(root / "batches");
    std::error_code ec;
    fs::remove_all(root, ec);  // this test's own temporary folder
    if (g_failures) {
        std::fprintf(stderr, "editor_new_mod_test: %d failure(s)\n", g_failures);
        return 1;
    }
    std::puts("editor_new_mod_test: ok");
    return 0;
}
