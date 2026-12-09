// World editor: the scene editor's commands (runtime/src/editor/scenes.h, commands_scene.cpp): scenes and
// their steps with undo, camera keys from the fly camera, the timeline and retiming, scrubbing, choices,
// walking paths, triggers, the native version, previews in the game, copy and paste, and a handle drag
// that shows in the game every step but is one undo step. With the docs path: every command is in the
// commands table of docs/mod-editor.md.
// Usage: editor_scene_test [docs/mod-editor.md]
#include "editor/strike_reach.h"
#include "editor/commands.h"
#include "editor/scenes.h"
#include "editor/demo_tracks.h"
#include "editor/demo_names.h"
#include "editor/stage_files.h"
#include "editor/marks.h"
#include "editor/bg_game.h"
#include "mods/story_world_manifest.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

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

// A game with a fly camera and a scene player: what the editor asks for is recorded.
struct FakeHost : editor::Host {
    editor::Place link_place;
    bool fly_on = true, testing = false, playing_now = false;
    editor::WorldPoint eye{1000, 1500, -201000}, target{300, 1100, -201500};
    std::vector<std::pair<editor::WorldPoint, editor::WorldPoint>> looks;
    int previews = 0, skips = 0, stops = 0, poses = 0, recreated = 0;
    story_notebook::ManifestScene last_scene;
    bool last_declared = false, last_restore = false;
    std::string last_mod;
    std::vector<std::string> in_place;  // the actors pose_actors moves in place (the others are created again)
    // the demo pickers: a game whose object name table has these names and whose archive "Dk" has files
    std::vector<uint32_t> played;
    bool stage_actor_names(std::vector<std::string>& out, std::string&) override { return out = {"Dk", "Ls1", "Tsubo", "Zz9"}, true; }
    bool archive_files(const std::string& archive, std::vector<std::string>& out, std::string& why) override {
        if (archive != "Dk") return why = "the game has no object archive called " + archive, false;
        return out = {"dk.bdl", "fly1.bck", "wait1.bck"}, true;
    }
    bool archive_joints(const std::string& archive, std::vector<std::string>& out, std::string& why) override {
        if (archive != "Dk") return why = "no joints", false;
        return out = {"dk_allroot", "j_dk_ashi_r3"}, true;
    }
    std::vector<std::string> game_archives() override { return {"Dk", "Kamome", "Link"}; }
    std::vector<NamedActor> more_actor_names() override { return {{"Tsubo", "Pot", "Always", "pot", "game objects"}}; }
    bool play_sound(uint32_t id, std::string&) override { played.push_back(id); return true; }
    FakeHost() {
        link_place.valid = true;
        link_place.stage = "sea";
        link_place.room = 11;
        link_place.position = {200, 1040, -201400};
    }
    bool apply_actors(const std::string&, const std::vector<story_notebook::ManifestActor>&, const std::vector<std::string>&, std::string&, std::string&) override {
        return true;
    }
    bool preview_actors(const std::string&, const std::vector<story_notebook::ManifestActor>&, const std::vector<std::string>& changed, std::vector<std::string>&,
                        std::string&) override {
        recreated += int(changed.size());
        return true;
    }
    bool pose_actors(const std::string&, const Value& list, std::vector<std::string>& moved, std::string&) override {
        ++poses;
        for (const auto& pose : list.array)
            if (std::find(in_place.begin(), in_place.end(), pose.get("id").string()) != in_place.end()) moved.push_back(pose.get("id").string());
        return true;
    }
    bool reload_room(std::string&) override { return true; }
    std::vector<std::pair<std::string, std::vector<int>>> stage_rooms() override { return {{"sea", {11}}}; }
    std::string warp_refusal;  // a refused warp (the game busy), as the game says it
    bool warp(const editor::Location&, std::string& why) override { if (!warp_refusal.empty()) return why = warp_refusal, false; return true; }
    editor::Place link() override { return link_place; }
    bool busy(std::string&) override { return false; }
    bool fly(bool, bool, std::string&) override { return true; }
    Value fly_state() override {
        Value v;
        v["on"] = fly_on;
        if (fly_on) {
            v["position"] = editor::point_value(eye);
            v["target"] = editor::point_value(target);
        }
        return v;
    }
    bool set_test_mode(bool on, std::string&) override { return testing = on, true; }
    std::vector<std::pair<unsigned, bool>> switches;  // set_stage_switch calls
    bool set_stage_switch(const std::string&, unsigned no, bool on, std::string&) override { return switches.push_back({no, on}), true; }
    bool test_mode() override { return testing; }
    bool reset_records(const std::string&, const std::vector<editor::Record>&, const std::vector<editor::Record>&, unsigned&, std::string&) override { return true; }
    bool test_state(bool, int, const std::string&, const std::vector<editor::Record>&, std::string&) override { return true; }
    editor::Place camera() override {
        editor::Place p = link_place;
        p.position = eye;
        return p;
    }
    bool ray(const editor::WorldPoint&, const editor::WorldPoint&, float, editor::WorldPoint& hit, std::string&) override {
        hit = {target.x, 1040, target.z};
        return true;
    }
    bool playing() override { return playing_now; }
    bool stop(std::string&) override { playing_now = false; return true; }
    float hour_set = -1;
    bool set_time(float hour, std::string&) override { hour_set = hour; return true; }
    std::string kind_now;
    unsigned options_now = 0, answered = 99;
    bool answer_scene(unsigned option, std::string&) override { answered = option; return true; }
    // play-testing over MCP: what the tools asked of the game
    uint32_t pressed = 0, press_frames = 0;
    float press_lx = 0, press_ly = 0;
    editor::WorldPoint walked{};
    float walk_within = 0;
    uint8_t given = 0;
    float defeat_radius = -1;
    bool press(uint32_t b, float lx, float ly, unsigned frames, std::string&) override { pressed = b, press_lx = lx, press_ly = ly, press_frames = frames; return true; }
    float touch_x = -1, touch_y = -1;
    unsigned touch_frames = 0;
    bool touch(float x, float y, unsigned frames, std::string&) override { touch_x = x, touch_y = y, touch_frames = frames; return true; }
    // marks: a folder of the test's own, the view the game "shows", the camera put at a view
    std::string marks_folder;
    bool pending_mark = false;
    editor::WorldPoint viewed_eye{}, viewed_target{};
    float viewed_fovy = -1;
    std::string marks_dir(const std::string& mod) override { return marks_folder.empty() ? std::string() : marks_folder + "/" + mod; }
    bool mark_snapshot(bool pending, editor::Value& snap, std::string& png, std::string& why) override {
        if (pending && !pending_mark) return why = "no mark is waiting for its note", false;
        pending_mark = false;
        snap["stage"] = link_place.stage, snap["room"] = link_place.room;
        snap["link"]["position"]["x"] = 200, snap["link"]["position"]["y"] = 1040, snap["link"]["position"]["z"] = -201400;
        snap["link"]["angle"] = 16384;
        snap["camera"]["eye"]["x"] = 100, snap["camera"]["eye"]["y"] = 1300, snap["camera"]["eye"]["z"] = -201000;
        snap["camera"]["target"]["x"] = 200, snap["camera"]["target"]["y"] = 1100, snap["camera"]["target"]["z"] = -201400;
        snap["camera"]["fovy"] = 48.5;
        snap["build"] = "test";
        png = pending ? "\x89PNG pending" : "\x89PNG fresh";
        return true;
    }
    bool view(const editor::WorldPoint& e, const editor::WorldPoint& t, float fovy, std::string&) override {
        viewed_eye = e, viewed_target = t, viewed_fovy = fovy;
        return true;
    }
    // check_marks: the marks it was given (here, elsewhere), a "now" picture per mark here, a job for the others
    std::vector<int> checked_here, checked_elsewhere;
    bool job_done = false, auto_on = false;
    bool check_marks(const std::string&, const std::string&, const std::string& checks, const std::vector<editor::Value>& here,
                     const std::vector<editor::Value>& elsewhere, editor::Value& out, std::string&) override {
        out["results"].type = editor::Value::Array;
        std::filesystem::create_directories(checks);
        for (const auto& m : here) {
            const int id = int(m.get("id").number);
            checked_here.push_back(id);
            const std::string now = checks + "/mark-" + std::to_string(id) + "-now.png";
            std::ofstream(now) << "now " << id;
            editor::Value r;
            r["id"] = id, r["state"] = m.get("resolved").type != editor::Value::Null ? (id == 1 ? "unchanged" : "changed") : "open";
            r["score"] = id == 1 ? 0.01 : 0.2, r["now"] = now;
            out["results"].array.push_back(r);
        }
        for (const auto& m : elsewhere) checked_elsewhere.push_back(int(m.get("id").number));
        if (!elsewhere.empty()) out["job"] = "job-1";
        return true;
    }
    bool check_results(const std::string&, const std::string& job, editor::Value& out, std::string& why) override {
        if (job != "job-1") return why = "no job " + job, false;
        out["done"] = job_done;
        if (!job_done) return out["running"] = true, true;
        editor::Value r;
        r["id"] = 3, r["state"] = "open", r["score"] = 0.3, r["background"] = true;
        out["results"].array.push_back(r);
        return true;
    }
    void set_auto_check(bool on) override { auto_on = on; }
    // agents: background_game's answers; snapshot writes a small file where asked
    std::string bg_action, bg_claim;
    bool background_game(const std::string&, const std::string& action, const std::string& claim, double seconds, editor::Value& out, std::string& why) override {
        bg_action = action, bg_claim = claim;
        if (action == "start") return out["claim"] = "c1", out["port"] = 47800, out["claim_seconds"] = seconds, true;
        if (claim != "c1") return why = "another agent uses the background game", false;
        return out["ready"] = true, true;
    }
    std::vector<std::string> shots;
    bool snapshot(const editor::WorldPoint&, const editor::WorldPoint&, float fovy, unsigned w, unsigned h, const std::string& path, std::string&) override {
        std::filesystem::create_directories(std::filesystem::path(path).parent_path());
        std::ofstream(path) << "png " << w << "x" << h << " fovy " << fovy;
        shots.push_back(path);
        return true;
    }
    bool auto_check() override { return auto_on; }
    bool walk_to(const editor::WorldPoint& to, float within, unsigned, std::string&) override { walked = to, walk_within = within; return true; }
    bool give_item(uint8_t item, std::string&) override { given = item; return true; }
    bool defeat_remove = false;
    bool defeat_enemies(float radius, bool remove, unsigned& count, std::string&) override { defeat_radius = radius, defeat_remove = remove, count = 3; return true; }
    bool look(const editor::WorldPoint& e, const editor::WorldPoint& t, std::string&) override {
        looks.push_back({e, t});
        return true;
    }
    bool preview_scene(const std::string& mod, const story_notebook::ManifestScene& scene, bool declared, bool restore, std::string&) override {
        ++previews;
        testing = true;
        last_mod = mod, last_scene = scene, last_declared = declared, last_restore = restore;
        return true;
    }
    bool scene_control(bool stop, std::string&) override {
        ++(stop ? stops : skips);
        return true;
    }
    Value scene_state() override {
        Value v;
        v["playing"] = previews > stops;
        v["scene"] = last_scene.id;
        if (!kind_now.empty()) {
            v["step_kind"] = kind_now;
            v["options"].type = Value::Array;
            for (unsigned k = 0; k < options_now; ++k) v["options"].array.push_back(Value("o" + std::to_string(k)));
        }
        return v;
    }
};

Value json(const char* text) { return mods::json::parse(text); }
bool ok(const Value& r) { return r.get("ok").boolean; }
Value params(const char* text) { return json(text); }
std::string err(const Value& r) { return r.get("error").string(); }

// Windfall: two uo2 residents, a skinned mod actor, a sign that starts the harbor scene.
const char* kManifest = R"({
  "format_version": 1, "id": "scene-test", "name": "Scene test", "version": "1.0.0", "kind": "content",
  "models": [{"id": "sprite-model", "kind": "skinned", "source": "assets/sprite.glb"}],
  "actors": [
    {"id": "guide", "actor": "resident", "parameters": {"resident": "uo2"}, "stage": "sea", "room": 11,
     "position": {"x": 100, "y": 1040, "z": -201500}, "lines": ["Come and see."]},
    {"id": "friend", "actor": "resident", "parameters": {"resident": "uo2"}, "stage": "sea", "room": 11,
     "position": {"x": 400, "y": 1040, "z": -201500}, "lines": ["The breeze."]},
    {"id": "sprite", "kind": "mod", "model": "sprite-model", "stage": "sea", "room": 11,
     "position": {"x": 300, "y": 1040, "z": -201500}, "collision": {"radius": 35, "height": 140, "mode": "solid"}},
    {"id": "sign", "actor": "sign", "stage": "sea", "room": 11, "position": {"x": -800, "y": 1040, "z": -201500},
     "flag": "sign-read", "lines": ["Look."], "then": [{"action": "scene", "id": "harbor"}]}
  ],
  "scenes": [
    {"id": "harbor", "steps": [
      {"type": "face", "actor": "guide", "position": {"x": 400, "y": 1040, "z": -201500}},
      {"type": "face", "actor": "friend", "position": {"x": 100, "y": 1040, "z": -201500}},
      {"type": "camera", "eye": {"x": -500, "y": 1350, "z": -201100}, "target": {"x": 250, "y": 1100, "z": -201500}, "frames": 240},
      {"type": "wait", "frames": 120},
      {"type": "end"}
    ]}
  ]
})";

const Value* scene_of(const editor::Session& s, const std::string& id) {
    for (const auto& sc : s.manifest("scene-test")->get("scenes").array)
        if (sc.get("id").string() == id) return &sc;
    return nullptr;
}
const Value& step_at(const editor::Session& s, const std::string& scene, size_t n) { return scene_of(s, scene)->get("steps").array[n - 1]; }
size_t steps(const editor::Session& s, const std::string& scene) { return scene_of(s, scene)->get("steps").array.size(); }
bool valid(const editor::Session& s) {
    std::vector<story_notebook::ManifestScene> parsed;
    std::string why;
    const bool good = story_notebook::parse_scenes(*s.manifest("scene-test"), parsed, why);
    if (!good) std::fprintf(stderr, "  invalid: %s\n", why.c_str());
    return good;
}
bool near(double a, double b) { return std::fabs(a - b) < 0.05; }

void scenes_and_steps() {
    FakeHost host;
    editor::Session s(&host);
    s.add_package("scene-test", "Scene test", "", json(kManifest));
    // a new scene: one end step
    Value r = s.run("add_scene", params(R"({"id": "meeting"})"));
    CHECK(ok(r) && r.get("result").get("scene").string() == "meeting");
    CHECK(steps(s, "meeting") == 1 && step_at(s, "meeting", 1).get("type").string() == "end");
    CHECK(!ok(s.run("add_scene", params(R"({"id": "meeting"})"))));
    CHECK(ok(s.run("add_scene")) && scene_of(s, "scene"));
    CHECK(ok(s.run("undo")) && !scene_of(s, "scene"));
    // every step type, each with defaults that pass the checks, before the end
    for (const char* type : {"camera", "say", "move", "face", "wait", "sound", "fade", "camera_path", "camera_follow", "animation", "walk", "particle"}) {
        Value p;
        p["scene"] = "meeting";
        p["type"] = type;
        r = s.run("add_scene_step", p);
        if (!ok(r)) std::fprintf(stderr, "  %s: %s\n", type, err(r).c_str());
        CHECK(ok(r));
    }
    CHECK(steps(s, "meeting") == 13 && step_at(s, "meeting", 13).get("type").string() == "end" && valid(s));
    // the camera took the fly camera's view
    CHECK(near(step_at(s, "meeting", 1).get("eye").get("x").number, 1000) && near(step_at(s, "meeting", 1).get("target").get("z").number, -201500));
    // fields over the defaults; a place in the list
    r = s.run("add_scene_step", params(R"({"scene": "meeting", "type": "wait", "at": 1, "fields": {"frames": 45, "id": "pause"}})"));
    CHECK(ok(r) && r.get("result").get("step").number == 1 && step_at(s, "meeting", 1).get("id").string() == "pause" &&
          step_at(s, "meeting", 1).get("frames").number == 45);
    // an unknown type, a bad field: refused, nothing changes
    const size_t before = s.undo_depth();
    CHECK(!ok(s.run("add_scene_step", params(R"({"scene": "meeting", "type": "dance"})"))));
    CHECK(!ok(s.run("add_scene_step", params(R"({"scene": "meeting", "type": "wait", "fields": {"tempo": 3}})"))));
    CHECK(s.undo_depth() == before);
    // edit several fields at once; by number and by id
    CHECK(ok(s.run("edit_scene_step", params(R"({"scene": "meeting", "step": "pause", "fields": {"frames": 90}})"))));
    CHECK(step_at(s, "meeting", 1).get("frames").number == 90);
    CHECK(ok(s.run("edit_scene_step", params(R"({"scene": "meeting", "step": 3, "fields": {"text": ["Hello there."]}})"))));
    CHECK(step_at(s, "meeting", 3).get("text").array[0].string() == "Hello there.");
    CHECK(ok(s.run("undo")) && step_at(s, "meeting", 3).get("text").array[0].string() == "...");
    CHECK(ok(s.run("redo")) && step_at(s, "meeting", 3).get("text").array[0].string() == "Hello there.");
    // move and duplicate
    CHECK(ok(s.run("move_scene_step", params(R"({"scene": "meeting", "step": "pause", "to": 3})"))));
    CHECK(step_at(s, "meeting", 3).get("id").string() == "pause");
    CHECK(ok(s.run("duplicate_scene_step", params(R"({"scene": "meeting", "step": "pause"})"))));
    CHECK(step_at(s, "meeting", 4).get("id").string() == "pause-2" && step_at(s, "meeting", 4).get("frames").number == 90);
    CHECK(!ok(s.run("duplicate_scene_step", params(R"({"scene": "meeting", "step": 15})"))));  // the end
    // remove; the end can't go (the scene must finish with one)
    const size_t n = steps(s, "meeting");
    CHECK(ok(s.run("remove_scene_step", params(R"({"scene": "meeting", "step": "pause-2"})"))) && steps(s, "meeting") == n - 1);
    Value last;
    last["scene"] = "meeting";
    last["step"] = int(n - 1);
    CHECK(!ok(s.run("remove_scene_step", last)));
    CHECK(valid(s));
    // undo takes back each command, one at a time
    const size_t depth = s.undo_depth();
    CHECK(ok(s.run("undo")) && steps(s, "meeting") == n && s.undo_depth() == depth - 1);
    CHECK(ok(s.run("redo")) && steps(s, "meeting") == n - 1);
}

void choices() {
    FakeHost host;
    editor::Session s(&host);
    s.add_package("scene-test", "Scene test", "", json(kManifest));
    // a choice comes with its two branches; the first branch goes on to the step after both
    Value r = s.run("add_scene_step", params(R"({"scene": "harbor", "type": "choice", "at": 4})"));
    CHECK(ok(r) && r.get("result").get("count").number == 3);
    CHECK(step_at(s, "harbor", 4).get("type").string() == "choice");
    const std::string a = step_at(s, "harbor", 4).get("options").array[0].get("next").string();
    const std::string b = step_at(s, "harbor", 4).get("options").array[1].get("next").string();
    CHECK(step_at(s, "harbor", 5).get("id").string() == a && step_at(s, "harbor", 6).get("id").string() == b);
    CHECK(step_at(s, "harbor", 5).get("next").string() == step_at(s, "harbor", 7).get("id").string());
    CHECK(valid(s));
    // labels, where an option leads, the default
    CHECK(ok(s.run("set_scene_choice", params(R"({"scene": "harbor", "step": 4, "option": 1, "label": "Watch"})"))));
    CHECK(step_at(s, "harbor", 4).get("options").array[0].get("text").string() == "Watch");
    CHECK(ok(s.run("set_scene_choice", params(R"({"scene": "harbor", "step": 4, "default": 2})"))) && step_at(s, "harbor", 4).get("default").number == 1);
    CHECK(!ok(s.run("set_scene_choice", params(R"({"scene": "harbor", "step": 4, "option": 1, "label": "This label is far too long for the native choice pane"})"))));
    CHECK(!ok(s.run("set_scene_choice", params(R"({"scene": "harbor", "step": 4, "option": 2, "next": 2})"))));  // backwards
    CHECK(!ok(s.run("set_scene_choice", params(R"({"scene": "harbor", "step": 3, "default": 1})"))));             // not a choice
    // option 2 straight to the end would leave its branch with nothing leading to it: refused, nothing changes
    const size_t depth = s.undo_depth();
    CHECK(!ok(s.run("set_scene_choice", params(R"({"scene": "harbor", "step": 4, "option": 2, "next": 8})"))));
    CHECK(s.undo_depth() == depth && step_at(s, "harbor", 4).get("options").array[1].get("next").string() == b && valid(s));
    // a step another one leads to can't go; renaming it moves the links along
    CHECK(!ok(s.run("remove_scene_step", params(R"({"scene": "harbor", "step": 5})"))));
    Value p;
    p["scene"] = "harbor";
    p["step"] = a;
    p["fields"]["id"] = "watch";
    CHECK(ok(s.run("edit_scene_step", p)));
    CHECK(step_at(s, "harbor", 4).get("options").array[0].get("next").string() == "watch");
    // the timeline knows the branches
    const Value t = s.run("scene_timeline", params(R"({"scene": "harbor"})")).get("result");
    CHECK(t.get("steps").array.size() == steps(s, "harbor"));
    bool branch = false;
    for (const auto& st : t.get("steps").array) branch = branch || st.get("branch").string() == "4:1";
    CHECK(branch);  // the default is option 2: option 1's step is a branch
    // undo all of it
    while (s.undo_depth()) CHECK(ok(s.run("undo")));
    CHECK(steps(s, "harbor") == 5);
}

void camera_keys_timeline_scrub() {
    FakeHost host;
    editor::Session s(&host);
    s.add_package("scene-test", "Scene test", "", json(kManifest));
    CHECK(ok(s.run("add_scene", params(R"({"id": "tour"})"))));
    // without a step: a camera step with the fly camera's view
    Value r = s.run("add_camera_key", params(R"({"scene": "tour"})"));
    CHECK(ok(r) && step_at(s, "tour", 1).get("type").string() == "camera" && step_at(s, "tour", 1).get("frames").number == 60);
    // on the camera step: it becomes a path from its view to the new one
    host.eye = {1200, 1500, -201000};
    CHECK(ok(s.run("add_camera_key", params(R"({"scene": "tour", "step": 1, "frames": 120})"))));
    const Value& path = step_at(s, "tour", 1);
    CHECK(path.get("type").string() == "camera_path" && path.get("points").array.size() == 2 && path.get("points").array[0].get("frames").number == 120 &&
          !path.get("points").array[1].object.contains("frames"));
    host.eye = {1400, 1500, -201000};
    CHECK(ok(s.run("add_camera_key", params(R"({"scene": "tour", "step": 1, "frames": 60})"))));
    CHECK(step_at(s, "tour", 1).get("points").array.size() == 3 && valid(s));
    // explicit eye and target; a key between
    CHECK(ok(s.run("add_camera_key", params(R"({"scene": "tour", "step": 1, "at": 2, "frames": 30, "eye": {"x": 1100, "y": 1600, "z": -201000}, "target": {"x": 300, "y": 1100, "z": -201500}})"))));
    CHECK(step_at(s, "tour", 1).get("points").array.size() == 4 && near(step_at(s, "tour", 1).get("points").array[1].get("eye").get("y").number, 1600));
    CHECK(!ok(s.run("add_camera_key", params(R"({"scene": "tour", "step": 1, "eye": {"x": 0, "y": 0, "z": 0}, "target": {"x": 0, "y": 0, "z": 0}})"))));
    // without the fly camera there is no view to take
    host.fly_on = false;
    CHECK(!ok(s.run("add_camera_key", params(R"({"scene": "tour", "step": 1})"))));
    host.fly_on = true;
    // set a key from the camera; remove keys down to a camera step
    host.eye = {900, 1450, -201100};
    CHECK(ok(s.run("set_camera_key", params(R"({"scene": "tour", "step": 1, "key": 4})"))));
    CHECK(near(step_at(s, "tour", 1).get("points").array[3].get("eye").get("x").number, 900));
    CHECK(ok(s.run("remove_camera_key", params(R"({"scene": "tour", "step": 1, "key": 2})"))) && step_at(s, "tour", 1).get("points").array.size() == 3);
    // the timeline: the path's keys at their times
    Value t = s.run("scene_timeline", params(R"({"scene": "tour"})")).get("result");
    CHECK(t.get("duration").number == 180);  // 120 + 60
    CHECK(t.get("steps").array[0].get("keys").array.size() == 3 && t.get("steps").array[0].get("keys").array[1].number == 120);
    // retime one key, then the whole path (scaled: each key keeps its share, the sum exact)
    CHECK(ok(s.run("retime_scene_step", params(R"({"scene": "tour", "step": 1, "key": 2, "frames": 90})"))));
    t = s.run("scene_timeline", params(R"({"scene": "tour"})")).get("result");
    CHECK(t.get("duration").number == 210);
    CHECK(ok(s.run("retime_scene_step", params(R"({"scene": "tour", "step": 1, "frames": 421})"))));
    t = s.run("scene_timeline", params(R"({"scene": "tour"})")).get("result");
    CHECK(t.get("duration").number == 421);
    const auto& pts = step_at(s, "tour", 1).get("points").array;
    CHECK(pts[0].get("frames").number + pts[1].get("frames").number == 421 && pts[0].get("frames").number == 241);
    CHECK(!ok(s.run("retime_scene_step", params(R"({"scene": "tour", "step": 1, "key": 3, "frames": 10})"))));  // the last key
    CHECK(!ok(s.run("retime_scene_step", params(R"({"scene": "tour", "step": 1, "frames": 0})"))));
    // a timed step: frames, "seconds" goes; an untimed one has no duration
    CHECK(ok(s.run("add_scene_step", params(R"({"scene": "tour", "type": "wait", "fields": {"frames": null, "seconds": 2}})"))));
    t = s.run("scene_timeline", params(R"({"scene": "tour"})")).get("result");
    CHECK(t.get("duration").number == 541 && t.get("steps").array[1].get("start").number == 421 && t.get("steps").array[1].get("frames").number == 120);
    CHECK(ok(s.run("retime_scene_step", params(R"({"scene": "tour", "step": 2, "frames": 30})"))));
    CHECK(!step_at(s, "tour", 2).object.contains("seconds") && step_at(s, "tour", 2).get("frames").number == 30);
    CHECK(ok(s.run("add_scene_step", params(R"({"scene": "tour", "type": "sound"})"))));
    CHECK(!ok(s.run("retime_scene_step", params(R"({"scene": "tour", "step": 3, "frames": 30})"))));
    // retiming undoes in one step each
    const double dur = s.run("scene_timeline", params(R"({"scene": "tour"})")).get("result").get("duration").number;
    CHECK(ok(s.run("undo")) && ok(s.run("undo")));  // the sound, the wait's retime
    CHECK(s.run("scene_timeline", params(R"({"scene": "tour"})")).get("result").get("duration").number == dur + 90);
    // scrubbing: the camera at a time; the fly camera shows it
    host.looks.clear();
    r = s.run("scrub_scene", params(R"({"scene": "tour", "time": 0})"));
    CHECK(ok(r) && host.looks.size() == 1 && near(r.get("result").get("eye").get("x").number, step_at(s, "tour", 1).get("points").array[0].get("eye").get("x").number));
    // half way along the first segment: smoothstep(0.5) = 0.5
    Value q;
    q["scene"] = "tour";
    q["time"] = step_at(s, "tour", 1).get("points").array[0].get("frames").number / 2;
    q["move"] = false;
    r = s.run("scrub_scene", q);
    const double x0 = step_at(s, "tour", 1).get("points").array[0].get("eye").get("x").number, x1 = step_at(s, "tour", 1).get("points").array[1].get("eye").get("x").number;
    CHECK(ok(r) && near(r.get("result").get("eye").get("x").number, (x0 + x1) / 2) && host.looks.size() == 1);
    // after the path: its last key holds
    r = s.run("scrub_scene", params(R"({"scene": "tour", "time": 100000, "move": false})"));
    CHECK(ok(r) && near(r.get("result").get("eye").get("x").number, step_at(s, "tour", 1).get("points").array.back().get("eye").get("x").number));
    // a pan: the eye moves along it
    CHECK(ok(s.run("edit_scene_step", params(R"({"scene": "harbor", "step": 3, "fields": {"pan": true, "eye_to": {"x": 500, "y": 1350, "z": -201100}, "target_to": {"x": 250, "y": 1100, "z": -201500}}})"))));
    r = s.run("scrub_scene", params(R"({"scene": "harbor", "time": 120, "move": false})"));
    CHECK(ok(r) && near(r.get("result").get("eye").get("x").number, 0) && r.get("result").get("step").number == 3);
    // before the first camera: nothing to show
    CHECK(!ok(s.run("scrub_scene", params(R"({"scene": "meeting-none", "time": 0})"))));
    CHECK(ok(s.run("add_scene", params(R"({"id": "dark"})"))));
    CHECK(!ok(s.run("scrub_scene", params(R"({"scene": "dark", "time": 0})"))));
}

void walking_paths_and_triggers() {
    FakeHost host;
    editor::Session s(&host);
    s.add_package("scene-test", "Scene test", "", json(kManifest));
    CHECK(ok(s.run("add_scene_step", params(R"({"scene": "harbor", "type": "walk"})"))));
    const size_t w = steps(s, "harbor") - 1;  // before the end
    Value p;
    p["scene"] = "harbor";
    p["step"] = int(w);
    CHECK(step_at(s, "harbor", w).get("actor").string() == "sprite");
    // a point where the camera looks (on the ground there), at Link, at a position
    CHECK(ok(s.run("add_walk_point", p)));
    CHECK(step_at(s, "harbor", w).get("points").array.size() == 3 && near(step_at(s, "harbor", w).get("points").array[2].get("y").number, 1040));
    Value q = p;
    q["from"] = "link";
    q["at"] = 1;
    CHECK(ok(s.run("add_walk_point", q)) && near(step_at(s, "harbor", w).get("points").array[0].get("x").number, 200));
    q = p;
    q["point"] = 2;
    q["position"]["x"] = 700, q["position"]["y"] = 1040, q["position"]["z"] = -201300;
    CHECK(ok(s.run("set_walk_point", q)) && near(step_at(s, "harbor", w).get("points").array[1].get("x").number, 700));
    q = p;
    q["point"] = 4;
    CHECK(ok(s.run("remove_walk_point", q)) && step_at(s, "harbor", w).get("points").array.size() == 3);
    q["point"] = 1;
    CHECK(ok(s.run("remove_walk_point", q)));
    CHECK(!ok(s.run("remove_walk_point", q)));  // two stay
    CHECK(valid(s));
    // not a walk
    Value r = p;
    r["step"] = 1;
    CHECK(!ok(s.run("add_walk_point", r)));
    // triggers: talk, an area around Link, none
    CHECK(ok(s.run("set_scene_trigger", params(R"({"scene": "harbor", "type": "talk", "actor": "guide"})"))));
    CHECK(scene_of(s, "harbor")->get("trigger").get("actor").string() == "guide");
    CHECK(!ok(s.run("set_scene_trigger", params(R"({"scene": "harbor", "type": "talk", "actor": "nobody"})"))));
    CHECK(ok(s.run("set_scene_trigger", params(R"({"scene": "harbor", "type": "area", "radius": 300})"))));
    const Value& t = scene_of(s, "harbor")->get("trigger");
    CHECK(t.get("type").string() == "area" && t.get("stage").string() == "sea" && t.get("room").number == 11 && near(t.get("position").get("x").number, 200) &&
          t.get("radius").number == 300);
    CHECK(t.get("again").type == Value::Null);
    CHECK(ok(s.run("set_scene_trigger", params(R"({"scene": "harbor", "type": "area", "radius": 300, "again": true})"))));
    CHECK(scene_of(s, "harbor")->get("trigger").get("again").boolean);
    CHECK(!ok(s.run("set_scene_trigger", params(R"({"scene": "harbor", "type": "room", "again": true})"))));
    CHECK(ok(s.run("set_scene_trigger", params(R"({"scene": "harbor", "type": "room", "at": "camera"})"))));
    CHECK(scene_of(s, "harbor")->get("trigger").get("type").string() == "room");
    CHECK(ok(s.run("set_scene_trigger", params(R"({"scene": "harbor", "type": "none"})"))) && !scene_of(s, "harbor")->object.contains("trigger"));
    CHECK(ok(s.run("undo")) && scene_of(s, "harbor")->get("trigger").get("type").string() == "room");
    // gap 6 (b): a villager's walk (uo2): from where it stands, at its own pace, as long as its points take
    Value fields;
    fields["scene"] = "harbor";
    fields["type"] = "walk";
    fields["fields"]["actor"] = "guide";
    CHECK(ok(s.run("add_scene_step", fields)));
    Value plain = json(kManifest);
    plain["actors"].array.erase(plain["actors"].array.begin() + 2);  // without the skinned sprite
    plain["models"].array.clear();
    editor::Session v(&host);
    v.add_package("scene-test", "Scene test", "", plain);
    CHECK(ok(v.run("add_scene_step", params(R"({"scene": "harbor", "type": "walk"})"))));
    const size_t vw = steps(v, "harbor") - 1;
    const Value& st = step_at(v, "harbor", vw);
    CHECK(st.get("actor").string() == "guide" && st.get("speed").number == 30 && !st.object.contains("frames") && near(st.get("points").array[0].get("x").number, 100));
    CHECK(valid(v));
    Value tl = v.run("scene_timeline", params(R"({"scene": "harbor"})"));
    CHECK(ok(tl));
    for (const auto& e : tl.get("result").get("steps").array)
        if (e.get("type").string() == "walk") CHECK(e.get("frames").number == 400);  // 200 units at 30 a second: 400 sixtieths
    plain["actors"].array[0]["parameters"]["resident"] = "ub1";  // no walk of its own: not a walker
    plain["actors"].array[1]["parameters"]["resident"] = "sa1";
    editor::Session u(&host);
    u.add_package("scene-test", "Scene test", "", plain);
    CHECK(!ok(u.run("add_scene_step", params(R"({"scene": "harbor", "type": "walk"})"))));
}

void native_version() {
    FakeHost host;
    editor::Session s(&host);
    s.add_package("scene-test", "Scene test", "", json(kManifest));
    Value r = s.run("native_scene", params(R"({"scene": "harbor"})"));
    CHECK(ok(r) && !r.get("result").get("eligible").boolean);  // none yet
    r = s.run("native_scene", params(R"({"scene": "harbor", "from_steps": true})"));
    CHECK(ok(r) && r.get("result").get("eligible").boolean);
    const Value& n = scene_of(s, "harbor")->get("native");
    CHECK(n.get("type").string() == "turn_camera" && n.get("actors").array.size() == 2 && n.get("actors").array[0].get("id").string() == "guide" &&
          near(n.get("actors").array[0].get("turn_to").get("x").number, 400));
    CHECK(n.get("camera").get("hold_ticks").number == 120 && n.get("wait_ticks").number == 180 && n.get("watchdog_ticks").number > n.get("timekeeper_ticks").number);
    CHECK(valid(s));
    // a say step can't be native: the native version stays, but would not play
    CHECK(ok(s.run("add_scene_step", params(R"({"scene": "harbor", "type": "say", "at": 1})"))));
    r = s.run("native_scene", params(R"({"scene": "harbor"})"));
    CHECK(ok(r) && !r.get("result").get("eligible").boolean && !r.get("result").get("why").string().empty());
    CHECK(!ok(s.run("native_scene", params(R"({"scene": "harbor", "from_steps": true})"))));
    // removed with null
    CHECK(ok(s.run("native_scene", params(R"({"scene": "harbor", "value": null})"))) && !scene_of(s, "harbor")->object.contains("native"));
    // a block that breaks the rules: refused by the validator
    CHECK(!ok(s.run("native_scene", params(R"({"scene": "harbor", "value": {"type": "turn_camera"}})"))));
    CHECK(ok(s.run("undo")) && scene_of(s, "harbor")->object.contains("native"));
    // another scene of the package (the sign starts the first one): checked with the package's scenes
    CHECK(ok(s.run("add_scene", params(R"({"id": "dock"})"))));
    for (const char* step : {R"({"scene": "dock", "type": "face", "fields": {"actor": "guide", "position": {"x": 0, "y": 1040, "z": -201500}}})",
                             R"({"scene": "dock", "type": "face", "fields": {"actor": "friend", "position": {"x": 500, "y": 1040, "z": -201500}}})",
                             R"({"scene": "dock", "type": "camera"})", R"({"scene": "dock", "type": "wait"})"})
        CHECK(ok(s.run("add_scene_step", params(step))));
    r = s.run("native_scene", params(R"({"scene": "dock", "from_steps": true})"));
    CHECK(ok(r) && r.get("result").get("eligible").boolean);
}

void previews() {
    FakeHost host;
    editor::Session s(&host);
    s.add_package("scene-test", "Scene test", "", json(kManifest));
    // the scene as the game started with it: its native version may play
    Value r = s.run("preview_scene", params(R"({"scene": "harbor"})"));
    CHECK(ok(r) && host.previews == 1 && host.last_declared && host.last_restore && host.last_scene.id == "harbor" && host.last_scene.steps.size() == 5);
    // edited: the edited steps play
    CHECK(ok(s.run("edit_scene_step", params(R"({"scene": "harbor", "step": 4, "fields": {"frames": 60}})"))));
    r = s.run("preview_scene", params(R"({"scene": "harbor", "restore": false})"));
    CHECK(ok(r) && !host.last_declared && !host.last_restore && host.last_scene.steps[3].frames == 60);
    // one step, a range: a scene of their own with an end
    r = s.run("preview_scene", params(R"({"scene": "harbor", "from": 3})"));
    CHECK(ok(r) && host.last_scene.id == "editor-preview" && host.last_scene.steps.size() == 2 && host.last_scene.steps[0].kind == story_notebook::SceneStep::Kind::Camera);
    r = s.run("preview_scene", params(R"({"scene": "harbor", "from": 2, "to": 4})"));
    CHECK(ok(r) && host.last_scene.steps.size() == 4 && r.get("result").get("from").number == 2 && r.get("result").get("to").number == 4);
    // a range inside a choice's branches: what leaves the range ends there
    CHECK(ok(s.run("add_scene_step", params(R"({"scene": "harbor", "type": "choice", "at": 4})"))));
    r = s.run("preview_scene", params(R"({"scene": "harbor", "from": 4, "to": 5})"));
    CHECK(ok(r) && host.last_scene.steps.front().kind == story_notebook::SceneStep::Kind::Choice);
    // the package is not changed by previews
    const size_t depth = s.undo_depth();
    CHECK(ok(s.run("preview_scene", params(R"({"scene": "harbor", "from": 1, "to": 2})"))) && s.undo_depth() == depth);
    // skip, stop, state
    CHECK(ok(s.run("skip_scene")) && host.skips == 1);
    CHECK(ok(s.run("scene_state")) && s.run("scene_state").get("result").get("playing").boolean);
    CHECK(ok(s.run("stop_scene")) && host.stops == 1);
    // not while playing
    host.playing_now = true;
    CHECK(!ok(s.run("preview_scene", params(R"({"scene": "harbor"})"))));
    host.playing_now = false;
    CHECK(!ok(s.run("preview_scene", params(R"({"scene": "nope"})"))));
    // without a game
    editor::Session offline(nullptr);
    offline.add_package("scene-test", "Scene test", "", json(kManifest));
    CHECK(!ok(offline.run("preview_scene", params(R"({"scene": "harbor"})"))));
}

void copy_paste_remove() {
    FakeHost host;
    editor::Session s(&host);
    s.add_package("scene-test", "Scene test", "", json(kManifest));
    // scenes: pasted under ids of their own, without a trigger
    CHECK(ok(s.run("set_scene_trigger", params(R"({"scene": "harbor", "type": "talk", "actor": "friend"})"))));
    CHECK(ok(s.run("copy", params(R"({"scenes": ["harbor"]})"))));
    Value r = s.run("paste");
    CHECK(ok(r) && r.get("result").get("ids").array[0].string() == "harbor-2" && scene_of(s, "harbor-2") && !scene_of(s, "harbor-2")->object.contains("trigger"));
    CHECK(ok(s.run("undo")) && !scene_of(s, "harbor-2"));
    // steps: before another scene's end
    CHECK(ok(s.run("add_scene", params(R"({"id": "other"})"))));
    CHECK(ok(s.run("copy", params(R"({"scene": "harbor", "steps": [3, 4]})"))));
    r = s.run("paste", params(R"({"scene": "other"})"));
    CHECK(ok(r) && steps(s, "other") == 3 && step_at(s, "other", 1).get("type").string() == "camera" && step_at(s, "other", 3).get("type").string() == "end");
    CHECK(!ok(s.run("copy", params(R"({"scene": "harbor", "steps": [5]})"))));  // an end
    // a choice only with its branches
    CHECK(ok(s.run("add_scene_step", params(R"({"scene": "harbor", "type": "choice", "at": 4})"))));
    CHECK(ok(s.run("copy", params(R"({"scene": "harbor", "steps": [4]})"))));
    CHECK(!ok(s.run("paste", params(R"({"scene": "other"})"))));
    CHECK(ok(s.run("copy", params(R"({"scene": "harbor", "steps": [4, 5, 6]})"))));
    r = s.run("paste", params(R"({"scene": "other", "before": 1})"));
    CHECK(ok(r) && steps(s, "other") == 6 && valid(s));
    // actors' copy and paste still work
    CHECK(ok(s.run("copy", params(R"({"ids": ["guide"]})"))) && ok(s.run("paste")));
    // a scene the sign starts can't be removed; another one can
    CHECK(!ok(s.run("remove_scene", params(R"({"id": "harbor", "confirm": true})"))));
    CHECK(!ok(s.run("remove_scene", params(R"({"id": "other"})"))));  // needs confirm
    const Value other_before = *scene_of(s, "other");
    CHECK(ok(s.run("remove_scene", params(R"({"id": "other", "confirm": true})"))) && !scene_of(s, "other"));
    // Undo brings the removed scene back as it was (its steps too); Redo removes it again
    CHECK(ok(s.run("undo")) && scene_of(s, "other") && *scene_of(s, "other") == other_before);
    CHECK(ok(s.run("redo")) && !scene_of(s, "other"));
    CHECK(ok(s.run("duplicate_scene", params(R"({"id": "harbor", "new_id": "harbor-copy"})"))) && scene_of(s, "harbor-copy") &&
          !scene_of(s, "harbor-copy")->object.contains("trigger"));
    // search finds a scene by a step's text
    CHECK(ok(s.run("edit_scene_step", params(R"({"scene": "harbor", "step": 4, "fields": {"text": ["Which lantern?"]}})"))));
    r = s.run("search", params(R"({"text": "lantern"})"));
    bool found = false;
    for (const auto& h : r.get("result").array) found = found || (h.get("kind").string() == "scene" && h.get("id").string() == "harbor");
    CHECK(found);
}

// A handle drag: the game shows the actor every step (in place where it can), the package keeps one
// change when the mouse is let go: one undo step for the whole drag.
void drag_is_one_undo_step() {
    FakeHost host;
    host.in_place = {"guide"};
    editor::Session s(&host);
    s.add_package("scene-test", "Scene test", "", json(kManifest));
    const Value before = *s.manifest("scene-test");
    for (int i = 1; i <= 60; i++) {
        Value poses;
        poses.type = Value::Array;
        Value pose;
        pose["id"] = "guide";
        pose["position"]["x"] = 100 + i * 5, pose["position"]["y"] = 1040, pose["position"]["z"] = -201500;
        poses.array.push_back(pose);
        std::vector<std::string> later;
        std::string why;
        CHECK(s.drag_preview("scene-test", poses, later, why));
    }
    CHECK(host.poses == 60 && host.recreated == 0);  // every step in place, nothing created again
    CHECK(s.undo_depth() == 0 && *s.manifest("scene-test") == before && s.log().empty());
    CHECK(ok(s.run("move_actor", params(R"({"id": "guide", "position": {"x": 400, "y": 1040, "z": -201400}})"))));
    CHECK(s.undo_depth() == 1);
    CHECK(ok(s.run("undo")) && *s.manifest("scene-test") == before);
    // a group: several actors per step, the ones that can't move in place are created again
    Value poses;
    poses.type = Value::Array;
    for (const char* id : {"guide", "friend"}) {
        Value pose;
        pose["id"] = id;
        pose["position"]["x"] = 10, pose["position"]["y"] = 1040, pose["position"]["z"] = -201500;
        poses.array.push_back(pose);
    }
    std::vector<std::string> later;
    std::string why;
    CHECK(s.drag_preview("scene-test", poses, later, why) && host.recreated == 1);
    CHECK(ok(s.run("move_actors", params(R"({"ids": ["guide", "friend"], "offset": {"x": 10, "y": 0, "z": 0}})"))) && s.undo_depth() == 1);
    // Esc: poses without places put the actors back where the package has them
    Value back;
    back.type = Value::Array;
    Value pose;
    pose["id"] = "guide";
    back.array.push_back(pose);
    CHECK(s.drag_preview("scene-test", back, later, why) && s.undo_depth() == 1);
    CHECK(!s.drag_preview("scene-test", params(R"([{"id": "nobody"}])"), later, why));
}


// A demo step built and edited key by key: lanes, poses at a frame (the preview), events, actors, curves,
// the game's own check, and undo / redo.

namespace fs = std::filesystem;
// a demo step's lanes (demo_lanes) and how many keys one has
Value demo_lanes_of(editor::Session& s, const char* scene, size_t step) {
    return s.run("demo_lanes", params(("{\"scene\": \"" + std::string(scene) + "\", \"step\": " + std::to_string(step) + "}").c_str())).get("result");
}
size_t lane_keys(const Value& lanes, const char* lane) {
    for (const auto& l : lanes.get("lanes").array)
        if (l.get("lane").string() == lane) return l.get("keys").array.size();
    return 0;
}
// a GLB 2.0 with one camera node "Shot" (yfov 40 degrees): translation keys (0,0,0) (1,2,3) (2,0,0) metres at 0, 1, 2 s,
// rotation keys identity at 0 and 1 s, a quarter turn about +y at 2 s
void write_camera_glb(const std::string& path) {
    std::vector<float> t = {0, 1, 2}, tr = {0, 0, 0, 1, 2, 3, 2, 0, 0};
    const float h = std::sqrt(0.5f);
    std::vector<float> rot = {0, 0, 0, 1, 0, 0, 0, 1, 0, h, 0, h};
    std::string bin;
    auto put = [&](const std::vector<float>& v) { bin.append(reinterpret_cast<const char*>(v.data()), v.size() * 4); };
    put(t), put(tr), put(rot);
    const std::string json = R"({"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"name": "Shot", "camera": 0}],
      "cameras": [{"type": "perspective", "perspective": {"yfov": 0.6981317, "znear": 0.1}}],
      "buffers": [{"byteLength": )" + std::to_string(bin.size()) + R"(}],
      "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 12}, {"buffer": 0, "byteOffset": 12, "byteLength": 36}, {"buffer": 0, "byteOffset": 48, "byteLength": 48}],
      "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "SCALAR"}, {"bufferView": 1, "componentType": 5126, "count": 3, "type": "VEC3"},
                    {"bufferView": 2, "componentType": 5126, "count": 3, "type": "VEC4"}],
      "animations": [{"name": "move", "samplers": [{"input": 0, "output": 1}, {"input": 0, "output": 2}],
                      "channels": [{"sampler": 0, "target": {"node": 0, "path": "translation"}}, {"sampler": 1, "target": {"node": 0, "path": "rotation"}}]}]})";
    std::string j = json;
    while (j.size() % 4) j += ' ';
    while (bin.size() % 4) bin += '\0';
    auto u32 = [](std::string& o, uint32_t v) { o.append(reinterpret_cast<const char*>(&v), 4); };
    std::string out = "glTF";
    u32(out, 2), u32(out, uint32_t(12 + 8 + j.size() + 8 + bin.size()));
    u32(out, uint32_t(j.size())), u32(out, 0x4E4F534A), out += j;
    u32(out, uint32_t(bin.size())), u32(out, 0x004E4942), out += bin;
    std::ofstream(path, std::ios::binary) << out;
}

void demo_steps() {
    FakeHost host;
    editor::Session s(&host);
    s.add_package("scene-test", "Scene test", "", json(kManifest));
    // the time of day for play-testing (set_time): 22 is passed to the game; out of range refused with the range
    CHECK(ok(s.run("set_time", params(R"({"hour": 22})"))) && host.hour_set == 22);
    {
        const Value bad = s.run("set_time", params(R"({"hour": 25})"));
        CHECK(!ok(bad) && err(bad).find("0..24") != std::string::npos && host.hour_set == 22);
    }
    // a mod model's continuous game effect (set_actor emitter): set, an unknown effect refused with the names, removed
    CHECK(ok(s.run("set_actor", params(R"({"mod": "scene-test", "id": "sprite", "property": "emitter",
        "value": {"effect": "smoke", "offset": {"x": 0, "y": 300, "z": 0}, "rate": 0.5, "scale": 2, "direction": {"x": 1, "y": 3, "z": 0}}})"))) && valid(s));
    {
        const Value bad = s.run("set_actor", params(R"({"mod": "scene-test", "id": "sprite", "property": "emitter", "value": {"effect": "steam"}})"));
        CHECK(!ok(bad) && err(bad).find("smoke, torch-flame, fire, sparks") != std::string::npos);
    }
    CHECK(ok(s.run("set_actor", params(R"({"mod": "scene-test", "id": "sprite", "property": "emitter", "value": null})"))) && valid(s));
    // a lamp's lit spot from data (set_actor light_spot on a mod actor): set, its ranges refused by the manifest's check
    CHECK(ok(s.run("set_actor", params(R"({"mod": "scene-test", "id": "sprite", "property": "light_spot",
        "value": {"spot": {"x": 0, "y": -2000, "z": 1200}, "radius": 460, "strength": 2, "color": "#fff2d0"}})"))) && valid(s));
    CHECK(!ok(s.run("set_actor", params(R"({"mod": "scene-test", "id": "sprite", "property": "light_spot", "value": {"spot": {"x": 0, "y": -2000, "z": 0}, "radius": 9000}})"))));
    CHECK(ok(s.run("set_actor", params(R"({"mod": "scene-test", "id": "sprite", "property": "light_spot", "value": null})"))) && valid(s));
    // a mod model's draw distance (set_actor cull_far): set, out of range refused, removed
    CHECK(ok(s.run("set_actor", params(R"({"mod": "scene-test", "id": "sprite", "property": "cull_far", "value": 10})"))) && valid(s));
    CHECK(!ok(s.run("set_actor", params(R"({"mod": "scene-test", "id": "sprite", "property": "cull_far", "value": 100})"))));
    CHECK(ok(s.run("set_actor", params(R"({"mod": "scene-test", "id": "sprite", "property": "cull_far", "value": null})"))) && valid(s));
    // a skinned model's look per material (set_model_materials): glow and color set, one removed, a static model refused
    CHECK(ok(s.run("set_model_materials", params(R"({"mod": "scene-test", "model": "sprite-model", "materials": {"glass": {"glow": 2, "color": [1.5, 1.2, 0.8]}, "band": {"glow": 1}}})"))) && valid(s));
    {
        const Value* md = nullptr;
        for (const auto& mv : s.manifest("scene-test")->get("models").array) if (mv.get("id").string() == "sprite-model") md = &mv;
        CHECK(md && md->get("materials").get("glass").get("glow").number == 2 && md->get("materials").object.size() == 2);
    }
    CHECK(!ok(s.run("set_model_materials", params(R"({"mod": "scene-test", "model": "sprite-model", "materials": {"glass": {"glow": 9}}})"))));  // the manifest's range
    CHECK(ok(s.run("set_model_materials", params(R"({"mod": "scene-test", "model": "sprite-model", "materials": {"glass": null, "band": null}})"))) &&
          !s.manifest("scene-test")->get("models").array[0].object.contains("materials"));
    CHECK(!ok(s.run("set_model_materials", params(R"({"mod": "scene-test", "model": "nobody", "materials": {}})"))));
    CHECK(ok(s.run("add_scene", params(R"({"id": "flight"})"))));
    // a new demo step: the fly camera's view as its first camera key, 120 frames (240 on the timeline)
    Value r = s.run("add_scene_step", params(R"({"scene": "flight", "type": "demo"})"));
    CHECK(ok(r));
    const size_t n = r.get("result").get("step").number;
    CHECK(step_at(s, "flight", n).get("type").string() == "demo" && valid(s));
    const std::string at = std::to_string(n);
    auto run = [&](const std::string& cmd, const std::string& extra) { return s.run(cmd, params(("{\"scene\": \"flight\", \"step\": " + at + ", " + extra + "}").c_str())); };
    Value t = s.run("scene_timeline", params(R"({"scene": "flight"})")).get("result");
    CHECK(t.get("duration").number == 240);
    // actors: a model from the game's archives, a mod character (the placed uo2), Link
    CHECK(ok(run("add_demo_actor", R"("actor": {"id": "bird", "actor": "Dk"})")));
    CHECK(ok(run("add_demo_actor", R"("actor": {"id": "guide", "character": "guide"})")));
    CHECK(!ok(run("add_demo_actor", R"("actor": {"id": "bird", "model": {"archive": "Dk", "file": "dk.bdl"}})")));  // ids are unique
    // a model actor's blink (btp, the game's texture pattern animation of its archive): set and removed; refused on a
    // game actor and for a file that isn't a .btp (the demo's own check)
    CHECK(ok(run("add_demo_actor", R"("actor": {"id": "hoho", "model": {"archive": "AhM", "file": "ah.bdl"}})")));
    CHECK(ok(run("edit_demo_actor", R"("id": "hoho", "fields": {"btp": {"archive": "AhM", "file": "maba.btp"}})")));
    CHECK(!ok(run("edit_demo_actor", R"("id": "hoho", "fields": {"btp": {"archive": "AhM", "file": "maba.bck"}})")));
    CHECK(!ok(run("edit_demo_actor", R"("id": "bird", "fields": {"btp": {"archive": "Dk", "file": "maba.btp"}})")));
    CHECK(ok(run("edit_demo_actor", R"("id": "hoho", "fields": {"btp": null})")));
    CHECK(ok(run("remove_demo_actor", R"("id": "hoho")")));
    // the room's own Ho Ho taken over (resident): his clips from the game_clips copy and his own archive; the timeline
    // lists him as a resident; refused with spawn, or with a second way of naming the actor
    // Link's face lane and his look at a place (faces, look_at position); refused on another actor; the face picker
    CHECK(ok(run("add_demo_actor", R"("actor": {"id": "hero", "actor": "Link", "modes": [{"frame": 0, "clip": "04_cl_cut7_odoroki.bck"}]})")));
    CHECK(ok(run("add_demo_event", R"("list": "faces", "actor": "hero", "event": {"frame": 30, "face": 18})")));
    CHECK(ok(run("add_demo_event", R"("list": "faces", "actor": "hero", "event": {"frame": 60, "face": "own"})")));
    CHECK(ok(run("add_demo_event", R"("list": "look_at", "actor": "hero", "event": {"frame": 0, "position": {"x": 0, "y": 900, "z": -3000}})")));
    CHECK(!ok(run("add_demo_event", R"("list": "faces", "actor": "bird", "event": {"frame": 30, "face": 18})")));
    CHECK(!ok(run("add_demo_event", R"("list": "faces", "actor": "hero", "event": {"frame": 0, "face": 2})")));  // on his clip's frame
    {
        const Value lanes = run("demo_lanes", "\"mod\": \"scene-test\"");
        bool face = false, look = false;
        for (const auto& e : lanes.get("result").get("events").array)
            for (const auto& it : e.get("items").array) {
                face |= e.get("list").string() == "faces" && it.get("label").string() == "his face 18";
                look |= e.get("list").string() == "look_at" && it.get("label").string() == "looks at 0,900,-3000";
            }
        CHECK(face && look);
        const Value faces = s.run("demo_choices", params(R"({"what": "link_faces", "query": "TEYORIME"})"));
        CHECK(ok(faces) && faces.get("result").get("items").array.size() == 2 && faces.get("result").get("items").array[1].get("face").number == 18);
    }
    CHECK(ok(run("remove_demo_actor", R"("id": "hero")")));
    CHECK(ok(run("add_demo_actor", R"("actor": {"id": "hoho", "resident": "Ah", "clips": [{"frame": 0, "archive": "AhM", "file": "arms_out.bck", "loop": false}, {"frame": 90, "archive": "Ah", "file": "ah_wait01.bck"}]})")));
    {
        bool listed = false;
        const Value lanes = run("demo_lanes", "\"mod\": \"scene-test\"");
        for (const auto& a : lanes.get("result").get("actors").array)
            listed |= a.get("id").string() == "hoho" && a.get("kind").string() == "resident" && a.get("name").string() == "Ah";
        CHECK(listed);
    }
    CHECK(!ok(run("edit_demo_actor", R"("id": "hoho", "fields": {"spawn": true})")));
    CHECK(!ok(run("add_demo_actor", R"("actor": {"id": "hoho2", "resident": "Ah", "actor": "Ah"})")));
    CHECK(ok(run("remove_demo_actor", R"("id": "hoho")")));
    // the bird's flight: three keys, smooth; a key replaced; one moved; the lane's curve
    CHECK(ok(run("set_demo_key", R"("lane": "bird.position", "frame": 0, "value": {"x": -2500, "y": 1800, "z": 3000})")));
    CHECK(ok(run("set_demo_key", R"("lane": "bird.position", "frame": 120, "value": {"x": 2500, "y": 900, "z": 3000}, "curve": "smooth")")));
    CHECK(ok(run("set_demo_key", R"("lane": "bird.position", "frame": 60, "value": {"x": 0, "y": 1500, "z": 3200})")));
    // the bird flies on while a message waits (moves_through_hold): set and taken off; refused on a demo actor without a
    // curve to move along (the guide)
    CHECK(ok(run("edit_demo_actor", R"("id": "bird", "fields": {"moves_through_hold": true})")));
    CHECK(!ok(run("edit_demo_actor", R"("id": "guide", "fields": {"moves_through_hold": true})")));
    CHECK(ok(run("edit_demo_actor", R"("id": "bird", "fields": {"moves_through_hold": null})")));
    CHECK(ok(run("set_demo_key", R"("lane": "bird.position", "frame": 60, "value": {"x": 0, "y": 1400, "z": 3200})")));
    CHECK(ok(run("move_demo_key", R"("lane": "bird.position", "frame": 60, "to": 50)")));
    CHECK(!ok(run("move_demo_key", R"("lane": "bird.position", "frame": 50, "to": 120)")));  // a key is there
    CHECK(!ok(run("set_demo_key", R"("lane": "bird.position", "frame": 121, "value": {"x": 0, "y": 0, "z": 0})")));  // past the end
    CHECK(!ok(run("set_demo_key", R"("lane": "camera.fovy", "frame": 0, "value": {"x": 0, "y": 0, "z": 0})")));  // a number lane
    CHECK(ok(run("set_demo_key", R"("lane": "camera.fovy", "frame": 0, "value": 55)")));
    CHECK(ok(run("set_demo_curve", R"("lane": "bird.position", "curve": "bspline")")));
    CHECK(!ok(run("set_demo_curve", R"("lane": "bird.position", "curve": "wobbly")")));
    // many keys at once (set_demo_keys): two lanes in one change, one undo step; replace; all or nothing
    {
        const size_t before = s.undo_depth();
        Value k = run("set_demo_keys", R"("lanes": {"camera.eye": [{"frame": 0, "value": {"x": 0, "y": 300, "z": -600}}, {"frame": 60, "value": {"x": 200, "y": 320, "z": -500}},
            {"frame": 120, "value": {"x": 400, "y": 340, "z": -400}}], "camera.roll": {"keys": [{"frame": 0, "value": 0}, {"frame": 120, "value": 5}], "curve": "smooth"}})");
        CHECK(ok(k) && k.get("result").get("keys").number == 5 && s.undo_depth() == before + 1);
        Value d = demo_lanes_of(s, "flight", n);
        CHECK(lane_keys(d, "camera.eye") == 3 && lane_keys(d, "camera.roll") == 2);
        CHECK(!ok(run("set_demo_keys", R"("lanes": {"camera.eye": [{"frame": 30, "value": {"x": 1, "y": 2, "z": 3}}], "camera.roll": [{"frame": 500, "value": 1}]})")));  // past the end: nothing
        CHECK(lane_keys(demo_lanes_of(s, "flight", n), "camera.eye") == 3);
        CHECK(ok(run("set_demo_keys", R"("replace": true, "lanes": {"camera.eye": [{"frame": 10, "value": {"x": 5, "y": 300, "z": -600}}]})")));
        CHECK(lane_keys(demo_lanes_of(s, "flight", n), "camera.eye") == 1);
        CHECK(ok(s.run("undo")) && lane_keys(demo_lanes_of(s, "flight", n), "camera.eye") == 3);
        CHECK(!ok(run("set_demo_keys", R"("lanes": {})")) && !ok(run("set_demo_keys", R"("lanes": {"camera.eye": [{"frame": 1.5, "value": {"x": 0, "y": 0, "z": 0}}]})")));
    }
    // many events at once (set_demo_events; set_demo_keys with "events"): one undo step, all or nothing, replace
    {
        const size_t before = s.undo_depth();
        Value e = run("set_demo_events", R"("events": [{"list": "clips", "actor": "bird", "event": {"frame": 60, "archive": "Dk", "file": "fly1.bck"}},
            {"list": "messages", "event": {"frame": 80, "text": "Look up!"}}, {"list": "sounds", "event": {"frame": 90, "id": 18437}}])");
        if (!ok(e)) std::fprintf(stderr, "  set_demo_events: %s\n", err(e).c_str());
        CHECK(ok(e) && e.get("result").get("events").number == 3 && s.undo_depth() == before + 1);
        const auto msgs = [&]() { return step_at(s, "flight", n).get("messages").array.size(); };
        const size_t m0 = msgs();
        CHECK(!ok(run("set_demo_events", R"("events": [{"list": "messages", "event": {"frame": 85, "text": "fine"}}, {"list": "clips", "event": {"frame": 0}}])")) && msgs() == m0);  // whose clip? nothing added
        CHECK(ok(run("set_demo_events", R"("replace": true, "events": [{"list": "messages", "event": {"frame": 70, "text": "Only this"}}])")) && msgs() == 1);
        CHECK(ok(s.run("undo")) && msgs() == m0);
        Value both = run("set_demo_keys", R"("lanes": {"camera.roll": [{"frame": 30, "value": 2}]}, "events": [{"list": "messages", "event": {"frame": 100, "text": "And this"}}])");
        CHECK(ok(both) && both.get("result").get("keys").number == 1 && both.get("result").get("events").number == 1 && msgs() == m0 + 1);
        CHECK(ok(s.run("undo")) && msgs() == m0);
        CHECK(!ok(run("set_demo_events", R"("events": [])")) && !ok(run("set_demo_events", R"("events": [{"list": "messages"}])")));
    }
    // a camera animated in Blender (import_demo_camera): a GLB with a camera node, its translation keyed at 0, 1 and 2 s
    // and its rotation (a quarter turn about y at 2 s), yfov 0.6981 (40 degrees)
    {
        const std::string glb = (fs::temp_directory_path() / "wwhd_demo_camera_test.glb").string();
        const std::string file = mods::json::dump(Value(glb));  // the path as a JSON string (a Windows path's backslashes escaped)
        CHECK(params(("{\"f\": " + mods::json::dump(Value(std::string("C:\\Users\\x\\Temp\\a.glb"))) + "}").c_str()).get("f").string() == "C:\\Users\\x\\Temp\\a.glb");
        write_camera_glb(glb);
        Value c = run("import_demo_camera", ("\"file\": " + file + ", \"distance\": 500, \"origin\": {\"x\": 1000, \"y\": 0, \"z\": 0}").c_str());
        if (!ok(c)) std::fprintf(stderr, "  import_demo_camera: %s\n", err(c).c_str());
        CHECK(ok(c) && c.get("result").get("camera").string() == "Shot" && c.get("result").get("keys").number == 3 && c.get("result").get("frames").number == 60 &&
              std::fabs(c.get("result").get("fovy").number - 40) < 0.1);
        const Value& st = step_at(s, "flight", n);
        const auto& eye = st.get("camera").get("eye").get("keys").array;
        const auto& target = st.get("camera").get("target").get("keys").array;
        CHECK(eye.size() == 3 && target.size() == 3 && eye[1].get("frame").number == 30);
        // at 1 s: the GLB's (1, 2, 3) metres plus the origin; its view down -z (no turn yet): the target 500 ahead
        CHECK(std::fabs(eye[1].get("value").get("x").number - 1100) < 0.5 && std::fabs(eye[1].get("value").get("y").number - 200) < 0.5 &&
              std::fabs(eye[1].get("value").get("z").number - 300) < 0.5);
        CHECK(std::fabs(target[0].get("value").get("z").number - (0 - 500)) < 0.5);
        // at 2 s a quarter turn about y: -z turns to -x
        CHECK(std::fabs(target[2].get("value").get("x").number - (eye[2].get("value").get("x").number - 500)) < 1);
        CHECK(lane_keys(demo_lanes_of(s, "flight", n), "camera.fovy") == 2);
        CHECK(!ok(run("import_demo_camera", ("\"file\": " + file + ", \"camera\": \"Other\"").c_str())));  // no such camera
        CHECK(!ok(run("import_demo_camera", ("\"file\": " + file + ", \"start\": 100").c_str())));        // past the demo's end
        fs::remove(glb);
        CHECK(ok(s.run("undo")) && lane_keys(demo_lanes_of(s, "flight", n), "camera.fovy") == 1);  // the import is one undo step
    }
    // the camera's target from the fly camera
    host.target = {100, 1200, -201300};
    CHECK(ok(run("set_demo_key", R"("lane": "camera.target", "frame": 120, "from": "camera")")));
    // events: a clip on the bird, a message, rain, the hour, the guide carried by the bird and let go
    CHECK(ok(run("add_demo_event", R"("list": "clips", "actor": "bird", "event": {"frame": 0, "archive": "Dk", "file": "fly1.bck"})")));
    CHECK(ok(run("add_demo_event", R"("list": "messages", "event": {"frame": 40, "text": "The Helmaroc King!"})")));
    CHECK(ok(run("add_demo_event", R"("list": "weather", "event": {"frame": 20, "rain": 1})")));
    CHECK(ok(run("add_demo_event", R"("list": "time", "event": {"frame": 10, "hour": 22})")));
    { Value a = run("add_demo_event", R"("list": "attach", "event": {"frame": 60, "actor": "guide", "to": "bird", "joint": "j_dk_ashi_r3"})"); if (!ok(a)) std::fprintf(stderr, "  attach: %s\n", err(a).c_str()); CHECK(ok(a)); }
    CHECK(ok(run("add_demo_event", R"("list": "detach", "event": {"frame": 100, "actor": "guide"})")));
    CHECK(!ok(run("add_demo_event", R"("list": "clips", "event": {"frame": 0, "archive": "Dk", "file": "fly1.bck"})")));  // whose clip?
    CHECK(!ok(run("add_demo_event", R"("list": "weather", "event": {"frame": 30, "rain": 5})")));  // the game's check: rain is 0..1
    // a room's door opened at a demo frame and closed again (doors); an action other than open or close is refused
    CHECK(ok(run("add_demo_event", R"("list": "doors", "event": {"frame": 20, "actor": "door10", "params": "0x00FF3F00", "action": "open"})")));
    CHECK(ok(run("add_demo_event", R"("list": "doors", "event": {"frame": 90, "actor": "door10", "action": "close"})")));
    CHECK(!ok(run("add_demo_event", R"("list": "doors", "event": {"frame": 30, "actor": "door10", "action": "slam"})")));
    // a one-shot puff on the bird (the game's landing smoke: emits 6 frames, each particle lives 40, rate 10) and its fade;
    // the demo's own check refuses a life of 0 and a fade before the particle
    CHECK(ok(run("add_demo_event", R"("list": "particles", "event": {"frame": 30, "id": 8231, "actor": "bird", "frames": 6, "life": 40, "rate": 10, "fade_out": {"frame": 90, "frames": 20}})")));
    CHECK(ok(run("edit_demo_event", R"("list": "particles", "index": 0, "fields": {"frames": 8})")));
    { const Value bad = run("add_demo_event", R"("list": "particles", "event": {"frame": 30, "id": 8231, "actor": "bird", "life": 0})"); CHECK(!ok(bad) && err(bad).find("life") != std::string::npos); }
    CHECK(!ok(run("add_demo_event", R"("list": "particles", "event": {"frame": 30, "id": 8231, "actor": "bird", "fade_out": {"frame": 20, "frames": 5}})")));
    CHECK(ok(run("edit_demo_event", R"("list": "messages", "index": 0, "fields": {"text": "Look up!"})")));
    CHECK(valid(s));
    // the lanes as the timeline draws them
    Value lanes = run("demo_lanes", "\"mod\": \"scene-test\"").get("result");
    if (lanes.object.contains("problem")) std::fprintf(stderr, "  problem: %s\n", lanes.get("problem").string().c_str());
    CHECK(lanes.get("frames").number == 120 && !lanes.object.contains("problem"));
    bool bird = false, fovy = false;
    for (const auto& l : lanes.get("lanes").array) {
        if (l.get("lane").string() == "bird.position") bird = l.get("keys").array.size() == 3 && l.get("keys").array[1].number == 50 && l.get("curve").string() == "bspline";
        if (l.get("lane").string() == "camera.fovy") fovy = l.get("kind").string() == "number";
    }
    CHECK(bird && fovy);
    int lists = 0;
    for (const auto& e : lanes.get("events").array) {
        const std::string l = e.get("list").string();
        if (l == "messages") lists += e.get("items").array[0].get("label").string() == "Look up!";
        if (l == "weather" || l == "time" || l == "attach" || l == "detach") ++lists;
        if (l == "clips") lists += e.get("actor").string() == "bird" && e.get("items").array[0].get("label").string() == "Dk/fly1.bck";
    }
    CHECK(lists == 6 && lanes.get("actors").array.size() == 2);
    // the pose at a frame: on the curve, in the world (no origin), the fly camera moved there
    Value pose = run("demo_pose", "\"frame\": 120").get("result");
    CHECK(near(pose.get("actors").array[0].get("position").get("x").number, 2500) && near(pose.get("camera").get("target").get("x").number, 100));
    CHECK(pose.get("camera").get("fovy").number == 55 && !host.looks.empty());
    pose = run("demo_pose", "\"frame\": 0, \"move\": false").get("result");
    CHECK(near(pose.get("actors").array[0].get("position").get("y").number, (5 * 1800 + 1400) / 6.0));  // bspline at the first key: (P0 + 4 P0 + P1) / 6
    // an origin at Link: keys from Link's place are relative to it, the pose is placed back at Link
    CHECK(ok(s.run("edit_scene_step", params(("{\"scene\": \"flight\", \"step\": " + at + ", \"fields\": {\"origin\": \"link\"}}").c_str()))));
    CHECK(ok(run("set_demo_key", R"("lane": "guide.position", "frame": 0, "from": "link")")));
    CHECK(near(step_at(s, "flight", n).get("actors").array[1].get("position").get("keys").array[0].get("value").get("x").number, 0));
    pose = run("demo_pose", "\"frame\": 0, \"move\": false").get("result");
    CHECK(near(pose.get("actors").array[1].get("position").get("x").number, 200) && near(pose.get("actors").array[1].get("position").get("z").number, -201400));
    // what the game refuses shows as the step's problem, and a refused edit changes nothing
    CHECK(!ok(run("remove_demo_actor", R"("id": "guide")")));  // the attachment names it
    CHECK(ok(run("remove_demo_event", R"("list": "detach", "index": 0)")));
    CHECK(ok(run("remove_demo_event", R"("list": "attach", "index": 0)")));
    CHECK(ok(run("remove_demo_actor", R"("id": "guide")")));
    // the spoken lines' checks: a line said by the bird with the camera looking away from it is flagged, Link turned away
    // from the speaker too; with the camera and Link turned to it the warnings go; a speaker the demo lacks is refused
    {
        auto st = [&](const std::string& fields) { return s.run("edit_scene_step", params(("{\"scene\": \"flight\", \"step\": " + at + ", \"fields\": " + fields + "}").c_str())); };
        CHECK(ok(st(R"({"origin": null, "camera": {"eye": {"keys": [{"frame": 0, "value": {"x": 0, "y": 200, "z": 0}}]}, "target": {"keys": [{"frame": 0, "value": {"x": 0, "y": 200, "z": -1000}}]}, "fovy": {"keys": [{"frame": 0, "value": 55}]}},
            "messages": [{"frame": 40, "text": "Over here!", "speaker": "bird"}]})")));
        CHECK(ok(run("add_demo_actor", R"("actor": {"id": "hero", "actor": "Link", "position": {"keys": [{"frame": 0, "value": {"x": 0, "y": 0, "z": 300}}]},
            "rotation": {"keys": [{"frame": 0, "value": {"x": 0, "y": 180, "z": 0}}]}})")));
        // the bird at frame 40: x about 0, z about 3000, ahead of +z; the camera looks to -z, Link faces -z
        Value w = run("demo_lanes", "\"mod\": \"scene-test\"").get("result").get("warnings");
        std::string all;
        for (const auto& x : w.array) all += x.string() + "; ";
        CHECK(all.find("bird (the speaker) is out of the camera's view") != std::string::npos && all.find("Link is not facing bird") != std::string::npos);
        CHECK(ok(st(R"({"camera": {"eye": {"keys": [{"frame": 0, "value": {"x": 0, "y": 1500, "z": 0}}]}, "target": {"keys": [{"frame": 0, "value": {"x": 0, "y": 1200, "z": 3000}}]}, "fovy": {"keys": [{"frame": 0, "value": 55}]}}})")));
        CHECK(ok(run("set_demo_key", R"("lane": "hero.rotation", "frame": 0, "value": {"x": 0, "y": 0, "z": 0})")));
        w = run("demo_lanes", "\"mod\": \"scene-test\"").get("result").get("warnings");
        all.clear();
        for (const auto& x : w.array) all += x.string() + "; ";
        CHECK(all.find("out of the camera's view") == std::string::npos && all.find("Link is not facing") == std::string::npos);
        const Value bad = st(R"({"messages": [{"frame": 40, "text": "Who?", "speaker": "nobody"}]})");
        CHECK(!ok(bad) && err(bad).find("unknown speaker nobody") != std::string::npos);
        CHECK(ok(run("remove_demo_actor", R"("id": "hero")")) && ok(st(R"({"messages": null})")));
    }
    // Link: whom his head follows (look_at, a list of his like his modes) and his keys from where he stands
    CHECK(ok(run("add_demo_actor", R"("actor": {"id": "hero", "actor": "Link"})")));
    CHECK(ok(run("add_demo_event", R"("list": "look_at", "actor": "hero", "event": {"frame": 20, "actor": "bird"})")));
    CHECK(ok(run("add_demo_event", R"("list": "look_at", "actor": "hero", "event": {"frame": 90, "actor": null})")));
    CHECK(!ok(run("add_demo_event", R"("list": "look_at", "actor": "bird", "event": {"frame": 0, "actor": "hero"})")));  // Link's only
    CHECK(!ok(run("add_demo_event", R"("list": "look_at", "actor": "hero", "event": {"frame": 0, "actor": "nobody"})")));  // the game's check
    CHECK(ok(s.run("edit_scene_step", params(("{\"scene\": \"flight\", \"step\": " + at + ", \"fields\": {\"origin\": {\"x\": 0, \"y\": 0, \"z\": 0}}}").c_str()))));
    CHECK(ok(run("set_demo_key", R"("lane": "hero.position", "frame": 0, "value": {"x": 0, "y": 0, "z": 300})")));
    CHECK(ok(run("edit_demo_actor", R"("id": "hero", "fields": {"position_relative": true})")) && valid(s));
    lanes = run("demo_lanes", "\"mod\": \"scene-test\"").get("result");
    bool looks = false, relative = false;
    for (const auto& e : lanes.get("events").array)
        if (e.get("list").string() == "look_at")
            looks = e.get("actor").string() == "hero" && e.get("items").array.size() == 2 && e.get("items").array[0].get("label").string() == "looks at bird" &&
                    e.get("items").array[1].get("label").string() == "looks ahead";
    for (const auto& a : lanes.get("actors").array) relative |= a.get("id").string() == "hero" && a.get("position_relative").boolean;
    if (lanes.object.contains("problem")) std::fprintf(stderr, "  problem: %s\n", lanes.get("problem").string().c_str());
    CHECK(looks && relative && !lanes.object.contains("problem"));
    pose = run("demo_pose", "\"frame\": 30, \"move\": false").get("result");
    const Value& hero = pose.get("actors").array[1];
    CHECK(hero.get("look_at").string() == "bird" && near(hero.get("position").get("x").number, 200) && near(hero.get("position").get("z").number, -201400 + 300));
    pose = run("demo_pose", "\"frame\": 100, \"move\": false").get("result");
    CHECK(!pose.get("actors").array[1].object.contains("look_at"));  // he looks ahead again
    // the whole demo's look (a string) shows as one event at frame 0 and becomes a list when it is edited
    CHECK(ok(run("edit_demo_actor", R"("id": "hero", "fields": {"look_at": "bird"})")));
    CHECK(ok(run("edit_demo_event", R"("list": "look_at", "actor": "hero", "index": 0, "fields": {"actor": "bird"})")));
    CHECK(step_at(s, "flight", n).get("actors").array[1].get("look_at").type == Value::Array);
    CHECK(ok(run("remove_demo_actor", R"("id": "hero")")));
    CHECK(ok(s.run("edit_scene_step", params(("{\"scene\": \"flight\", \"step\": " + at + ", \"fields\": {\"origin\": \"link\"}}").c_str()))));
    // the demo's fades: in from white after a hold, out to a warm colour at a frame; demo_lanes reports them for the timeline
    CHECK(ok(s.run("edit_scene_step", params(("{\"scene\": \"flight\", \"step\": " + at +
        ", \"fields\": {\"fade_in\": {\"hold\": 10, \"color\": [1, 1, 1]}, \"fade_out\": {\"frame\": 100, \"frames\": 20, \"color\": [1, 0.9, 0.8]}}}").c_str()))) && valid(s));
    lanes = run("demo_lanes", "\"mod\": \"scene-test\"").get("result");
    CHECK(!lanes.object.contains("problem") && lanes.get("fade_in").get("hold").number == 10 && lanes.get("fade_in").get("color").array.size() == 3 &&
          lanes.get("fade_out").get("frame").number == 100 && near(lanes.get("fade_out").get("color").array[1].number, 0.9));
    // a colour the game refuses is refused, with the game's reason, and changes nothing
    {
        const Value bad = s.run("edit_scene_step", params(("{\"scene\": \"flight\", \"step\": " + at + ", \"fields\": {\"fade_out\": {\"frame\": 100, \"color\": [2, 0, 0]}}}").c_str()));
        CHECK(!ok(bad) && err(bad).find("fade_out color") != std::string::npos && step_at(s, "flight", n).get("fade_out").get("color").array[0].number == 1);
    }
    CHECK(ok(s.run("edit_scene_step", params(("{\"scene\": \"flight\", \"step\": " + at + ", \"fields\": {\"fade_in\": null, \"fade_out\": null}}").c_str()))));
    // undo and redo of key edits
    CHECK(ok(run("remove_demo_key", R"("lane": "bird.position", "frame": 50)")));
    CHECK(step_at(s, "flight", n).get("actors").array[0].get("position").get("keys").array.size() == 2);
    CHECK(ok(s.run("undo")) && step_at(s, "flight", n).get("actors").array[0].get("position").get("keys").array.size() == 3);
    CHECK(ok(s.run("redo")) && step_at(s, "flight", n).get("actors").array[0].get("position").get("keys").array.size() == 2);
    // a lane goes with its last key
    CHECK(ok(run("remove_demo_key", R"("lane": "camera.fovy", "frame": 0)")) && !step_at(s, "flight", n).get("camera").object.contains("fovy"));
    CHECK(!ok(s.run("set_demo_key", params(R"({"scene": "flight", "step": 1, "lane": "camera.eye", "frame": 0, "value": {"x": 0, "y": 0, "z": 0}})"))) || step_at(s, "flight", 1).get("type").string() == "demo");
    CHECK(valid(s));
}

// Issue #285: a demo with Link whose keys the camera never sees. The editor says so (the lanes'
// warnings, the preview's status line); the first position key goes to Link, not to the world's
// (0,0,0); with the game not running it takes the value the editor gives.
void demo_actor_out_of_view() {
    FakeHost host;
    editor::Session s(&host);
    s.add_package("scene-test", "Scene test", "", json(kManifest));
    CHECK(ok(s.run("add_scene", params(R"({"id": "intro"})"))));
    const size_t n = s.run("add_scene_step", params(R"({"scene": "intro", "type": "demo"})")).get("result").get("step").number;
    const std::string at = std::to_string(n);
    auto run = [&](const std::string& cmd, const std::string& extra) { return s.run(cmd, params(("{\"scene\": \"intro\", \"step\": " + at + ", " + extra + "}").c_str())); };
    auto warnings = [&]() { return run("demo_lanes", "\"mod\": \"scene-test\"").get("result").get("warnings").array; };
    CHECK(ok(run("add_demo_actor", R"("actor": {"id": "link", "actor": "Link"})")));
    CHECK(ok(run("add_demo_event", R"("list": "modes", "actor": "link", "event": {"frame": 5, "mode": "walk"})")));
    // no position key: he stays where he stands, which only the game knows: not judged here; the preview (the game's
    // place) judges him there: standing where the fly camera looks, in the picture
    auto w = warnings();
    CHECK(w.empty());
    {
        const Value pr = s.run("preview_scene", params(R"({"scene": "intro"})"));
        CHECK(ok(pr) && pr.get("result").get("note").string().find("not in the picture") == std::string::npos);
    }
    // the editor's first key (Add key): at Link, although the editor also gives (0,0,0)
    CHECK(ok(run("set_demo_key", R"("lane": "link.position", "frame": 0, "from": "link", "value": {"x": 0, "y": 0, "z": 0})")));
    const Value& key = step_at(s, "intro", n).get("actors").array[0].get("position").get("keys").array[0].get("value");
    CHECK(near(key.get("x").number, 200) && near(key.get("z").number, -201400));
    CHECK(warnings().empty());  // Link stands where the fly camera looked: in the picture
    // keys 6000 units away (the fly camera elsewhere when they were made): never in the camera's view
    CHECK(ok(run("set_demo_key", R"("lane": "link.position", "frame": 0, "value": {"x": 6200, "y": 1040, "z": -201400})")));
    CHECK(ok(run("set_demo_key", R"("lane": "link.position", "frame": 41, "value": {"x": 6500, "y": 1040, "z": -201400})")));
    w = warnings();
    CHECK(w.size() == 1 && w[0].string().find("link is never in the demo camera's view") != std::string::npos);
    // a scene that belongs elsewhere (its trigger in sea room 14, where its characters are): refused with the warp to
    // use while Link is in room 11; with Link there it plays
    {
        CHECK(ok(s.run("set_scene", params(R"({"id": "intro", "property": "trigger", "value": {"type": "area", "stage": "sea", "room": 14, "position": {"x": 0, "y": 0, "z": 0}, "radius": 100}})"))));
        const Value away = s.run("preview_scene", params(R"({"scene": "intro"})"));
        CHECK(!ok(away) && err(away).find("plays at its trigger's place (sea room 14)") != std::string::npos && err(away).find("warp with {\"stage\": \"sea\", \"room\": 14}") != std::string::npos);
        host.link_place.room = 14;
        CHECK(ok(s.run("preview_scene", params(R"({"scene": "intro"})"))));
        host.link_place.room = 11;
        CHECK(ok(s.run("set_scene", params(R"({"id": "intro", "property": "trigger", "value": null})"))));
    }
    // the preview plays it, and its status line says why Link isn't in the picture
    Value r = s.run("preview_scene", params(R"({"scene": "intro"})"));
    CHECK(ok(r) && r.get("result").get("note").string().find("not in the picture: link is never") != std::string::npos);
    // behind the camera: also not seen; in front of it, within its picture: seen
    CHECK(ok(run("set_demo_key", R"("lane": "link.position", "frame": 41, "value": {"x": 1700, "y": 1900, "z": -200500})")));
    CHECK(warnings().size() == 1);
    CHECK(ok(run("set_demo_key", R"("lane": "link.position", "frame": 41, "value": {"x": 100, "y": 1000, "z": -201700})")));
    CHECK(warnings().empty());
    // his keys from where he stands (position_relative): offsets, not world places; not judged offline, and the preview
    // places them at Link: a few steps from where he stands, in the picture
    {
        CHECK(ok(run("set_demo_key", R"("lane": "link.position", "frame": 0, "value": {"x": 0, "y": 0, "z": 0})")));
        CHECK(ok(run("set_demo_key", R"("lane": "link.position", "frame": 41, "value": {"x": 0, "y": 0, "z": 300})")));
        CHECK(ok(run("edit_demo_actor", R"("id": "link", "fields": {"position_relative": true})")));
        CHECK(warnings().empty());
        const Value pr = s.run("preview_scene", params(R"({"scene": "intro"})"));
        CHECK(ok(pr) && pr.get("result").get("note").string().find("not in the picture") == std::string::npos);
        CHECK(ok(run("edit_demo_actor", R"("id": "link", "fields": {"position_relative": null})")));
        CHECK(ok(run("set_demo_key", R"("lane": "link.position", "frame": 41, "value": {"x": 100, "y": 1000, "z": -201700})")));
        CHECK(ok(run("set_demo_key", R"("lane": "link.position", "frame": 0, "value": {"x": 6200, "y": 1040, "z": -201400})")));
    }
    // a game actor and a mod character the same way
    CHECK(ok(run("add_demo_actor", R"("actor": {"id": "pig", "actor": "Kb"})")));
    CHECK(ok(run("add_demo_actor", R"("actor": {"id": "guide", "character": "guide"})")));
    CHECK(ok(run("set_demo_key", R"("lane": "pig.position", "frame": 0, "value": {"x": 9000, "y": 1040, "z": -201400})")));
    CHECK(ok(run("set_demo_key", R"("lane": "guide.position", "frame": 0, "from": "link")")));
    w = warnings();
    CHECK(w.size() == 1 && w[0].string().rfind("pig is never", 0) == 0);
    // the game not running: "from" falls back to the value given with it, or is refused without one
    host.link_place.valid = false;
    CHECK(ok(run("set_demo_key", R"("lane": "pig.position", "frame": 10, "from": "link", "value": {"x": 300, "y": 1100, "z": -201500})")));
    CHECK(!ok(run("set_demo_key", R"("lane": "pig.position", "frame": 20, "from": "link")")));
    CHECK(valid(s));
}

// The demo step's pickers: names for sounds, particles and actors, an archive's files and joints, the
// suggested ids, the sound preview; and the BFRES bone reader behind the joint lists.
void demo_pickers() {
    FakeHost host;
    editor::Session s(&host);
    auto items = [&](const char* json) {
        const Value r = s.run("demo_choices", params(json));
        CHECK(ok(r));
        return r.get("result").get("items");
    };
    // sounds and particles: ids with readable names, searchable
    const Value sounds = items(R"({"what": "sounds"})");
    CHECK(sounds.array.size() == editor::sound_names().size() && sounds.array.size() > 200);
    const Value splash = items(R"({"what": "sounds", "query": "fall water"})");
    CHECK(!splash.array.empty() && splash.array[0].get("code").string().find("FALL_WATER") != std::string::npos && splash.array[0].get("id").number > 0);
    CHECK(items(R"({"what": "particles", "query": "smoke"})").array.size() >= 3);
    {   // the ground's dust (Link's steps and landings, the game's own everywhere): "dust" finds it
        const Value dust = items(R"({"what": "particles", "query": "dust"})");
        CHECK(!dust.array.empty() && dust.array[0].get("id").number == 0x2022 && dust.array[0].get("label").string().find("everywhere") != std::string::npos);
    }
    CHECK(editor::sound_label(0x6918).find("fall water") != std::string::npos && editor::sound_label(0x12345) == "0x12345");
    // actors: ours, the editor's catalogues, then the game's other names; a listed name the game lacks is dropped
    const Value actors = items(R"({"what": "actors"})");
    auto actor = [&](const std::string& name) -> const Value* {
        for (const auto& a : actors.array)
            if (a.get("actor").string() == name) return &a;
        return nullptr;
    };
    CHECK(actor("Dk") && actor("Dk")->get("id").string() == "helmaroc" && actor("Dk")->get("archive").string() == "Dk");
    CHECK(actor("Tsubo") && actor("Tsubo")->get("label").string() == "Pot");
    CHECK(actor("Zz9") && actor("Zz9")->get("group").string() == "other");
    CHECK(!actor("Cb1"));  // ours, but not in this game's table
    CHECK(items(R"({"what": "actors", "query": "aryll"})").array.size() == 1);
    // an archive's files and joints; refused for an unknown one
    CHECK(items(R"({"what": "files", "archive": "Dk", "query": "bck"})").array.size() == 2);
    CHECK(items(R"({"what": "joints", "archive": "Dk"})").array.size() == 2);
    CHECK(!ok(s.run("demo_choices", params(R"({"what": "files", "archive": "Nope"})"))));
    CHECK(!ok(s.run("demo_choices", params(R"({"what": "colours"})"))));
    CHECK(items(R"({"what": "link_modes"})").array.size() == editor::link_mode_names().size());
    CHECK(items(R"({"what": "archives", "query": "kam"})").array.size() == 1);
    // the sound preview goes to the game
    CHECK(ok(s.run("play_sound", params(R"({"id": 26904})"))) && host.played == std::vector<uint32_t>{26904});
    CHECK(!ok(s.run("play_sound", params(R"({})"))));
    // suggested ids: from the choice, unique in the demo
    CHECK(editor::suggest_demo_id("helmaroc", {}) == "helmaroc");
    CHECK(editor::suggest_demo_id("Helmaroc King (the one)", {}) == "helmaroc-king-the");
    CHECK(editor::suggest_demo_id("link", {"link", "link-2"}) == "link-3");
    CHECK(editor::suggest_demo_id("!!", {}) == "actor");
    CHECK(editor::matches_query("voice: pig normal", "PIG voice") && !editor::matches_query("voice: pig normal", "pig turn"));
    // BFRES bones: a synthetic file with one model of two bones
    std::vector<uint8_t> b(0x200, 0);
    auto put32 = [&](size_t at, uint32_t v) { b[at] = uint8_t(v >> 24), b[at + 1] = uint8_t(v >> 16), b[at + 2] = uint8_t(v >> 8), b[at + 3] = uint8_t(v); };
    auto rel = [&](size_t at, size_t to) { put32(at, uint32_t(int32_t(to) - int32_t(at))); };
    auto text = [&](size_t at, const char* t) { std::memcpy(&b[at], t, std::strlen(t)); };
    text(0, "FRES");
    rel(0x20, 0x40);                       // the model group
    put32(0x44, 1);                        // one model (after the root entry)
    rel(0x40 + 8 + 16 + 8, 0x180);         // its name
    rel(0x40 + 8 + 16 + 12, 0x80);         // its data
    text(0x80, "FMDL");
    rel(0x80 + 12, 0xA0);                  // the skeleton
    text(0xA0, "FSKL");
    rel(0xA0 + 0x10, 0xC0);                // the bone group
    put32(0xC4, 2);
    rel(0xC0 + 8 + 16 + 8, 0x188);
    rel(0xC0 + 8 + 32 + 8, 0x190);
    text(0x180, "bird");
    text(0x188, "root");
    text(0x190, "j_wing");
    CHECK((editor::bfres_bones(b) == std::vector<std::string>{"root", "j_wing"}));
    CHECK(editor::bfres_bones(std::vector<uint8_t>(16, 0)).empty());
}

// the game's music: list_game_music lists its tracks; add_scene_step music with a bgm plays it, without the default cue
void game_music() {
    FakeHost host;
    editor::Session s(&host);
    s.add_package("scene-test", "Scene test", "", json(kManifest));
    Value r = s.run("list_game_music", params(R"({"has": "MBOSS"})"));
    CHECK(ok(r) && r.get("result").get("tracks").array.size() == 2 && r.get("result").get("tracks").array[0].get("name").string() == "MBOSS");
    CHECK(ok(s.run("add_scene", params(R"({"id": "court"})"))));
    r = s.run("add_scene_step", params(R"({"scene": "court", "type": "music", "fields": {"bgm": "MBOSS"}})"));
    CHECK(ok(r) && step_at(s, "court", 1).get("bgm").string() == "MBOSS" && step_at(s, "court", 1).get("cue").type == Value::Null);
    CHECK(!ok(s.run("add_scene_step", params(R"({"scene": "court", "type": "music", "fields": {"bgm": "NO_SUCH"}})"))));
}

void docs_table(const char* path) {
    std::ifstream f(path);
    std::stringstream text;
    text << f.rdbuf();
    const std::string doc = text.str();
    CHECK(!doc.empty());
    for (const auto& c : editor::command_list()) {
        const bool listed = doc.find("| `" + c.name + "`") != std::string::npos || doc.find(", `" + c.name + "`") != std::string::npos;
        if (!listed) std::fprintf(stderr, "  not in the commands table: %s\n", c.name.c_str());
        CHECK(listed);
    }
}

}  // namespace

// gap 9: the shots a mod's stages play by their own code (a gate's camera shot): listed with their source, shown
// read-only, previewed through the switch that makes the gate order them
void stage_event_scenes() {
    FakeHost host;
    editor::Session s(&host);
    s.add_package("gates", "Gates", "", json(R"({"format_version": 1, "id": "gates", "name": "Gates", "version": "1.0.0", "kind": "content",
      "scenes": [{"id": "hello", "steps": [{"type": "wait", "frames": 10}, {"type": "end"}]}],
      "stages": [{"id": "keep", "template": "Cave01", "kind": "dungeon", "entrance": {"stage": "sea", "room": 34, "point": 1},
        "rooms": [{"room": 0, "ground": "assets/a.glb", "spawns": [{"point": 0, "position": {"x": 0, "y": 0, "z": 0}}],
          "actors": [{"id": "plate", "actor": "floor_switch", "sets": "open", "position": {"x": 0, "y": 0, "z": 0}},
                     {"id": "door", "actor": "shutter", "switch": "open", "position": {"x": 1000, "y": 0, "z": 0}, "angle": 90,
                      "camera": {"position": {"x": 1000, "y": 300, "z": 800}, "target": {"x": 1000, "y": 100, "z": 0}, "seconds": 2}}]}]}]})"));
    Value r = s.run("list_scenes");
    CHECK(ok(r));
    const auto& list = r.get("result").array;
    CHECK(list.size() == 2 && list[0].get("source").string() == "data" && list[1].get("source").string() == "stage_event" &&
          list[1].get("id").string() == "stage:keep/HYSDOOROPEN" && list[1].get("ordered_by").get("id").string() == "door" && list[1].get("previewable").boolean);
    r = s.run("get_scene", params(R"({"id": "stage:keep/HYSDOOROPEN"})"));
    CHECK(ok(r) && r.get("result").get("read_only").boolean && near(r.get("result").get("camera").get("eye").get("z").number, 800) &&
          near(r.get("result").get("hold_seconds").number, 2) && r.get("result").get("cuts").array.size() == 3);
    CHECK(!ok(s.run("get_scene", params(R"({"id": "stage:keep/NOPE"})"))));
    r = s.run("preview_scene", params(R"({"scene": "stage:keep/HYSDOOROPEN"})"));
    CHECK(!ok(r) && r.get("error").string().find("test mode") != std::string::npos && host.switches.empty());
    host.testing = true;
    r = s.run("preview_scene", params(R"({"scene": "stage:keep/HYSDOOROPEN"})"));
    CHECK(ok(r) && r.get("result").get("source").string() == "stage_event" && host.switches.size() == 1 && host.switches[0].second &&
          r.get("result").get("switch").number == host.switches[0].first);
    // set_stage_switch in the editor's view: the game is held, so the answer says the stage answers when Play resumes;
    // while playing it says nothing more
    host.playing_now = false;
    r = s.run("set_stage_switch", params(R"({"mod": "gates", "switch": "open"})"));
    CHECK(ok(r) && host.switches.size() == 2 && !r.get("result").get("playing").boolean && r.get("result").get("note").string().find("when Play resumes") != std::string::npos);
    host.playing_now = true;
    r = s.run("set_stage_switch", params(R"({"mod": "gates", "switch": "open", "on": false})"));
    CHECK(ok(r) && host.switches.size() == 3 && !host.switches[2].second && r.get("result").get("playing").boolean && !r.get("result").object.contains("note"));
}

// play-testing over MCP: press (names, a stick, frames), walk_to (only while playing), give_item (the game's numbers,
// both names of a piece of heart, the small key), defeat_enemies; their refusals name what is accepted
// a previewed scene's message or choice answered over MCP (answer_scene): A at a line, the option at a choice, refused
// when nothing plays, an option at a line, and an option the choice hasn't
void answer_scenes() {
    FakeHost host;
    editor::Session s(&host);
    s.add_package("scene-test", "Scene test", "", json(kManifest));
    Value bad = s.run("answer_scene", params(R"({})"));
    CHECK(!ok(bad) && err(bad).find("preview_scene first") != std::string::npos);
    host.previews = 1, host.kind_now = "say";
    CHECK(ok(s.run("answer_scene", params(R"({})"))) && host.answered == 0);
    bad = s.run("answer_scene", params(R"({"option": 2})"));
    CHECK(!ok(bad) && err(bad).find("not at a choice") != std::string::npos);
    host.kind_now = "choice", host.options_now = 3;
    CHECK(ok(s.run("answer_scene", params(R"({"option": 3})"))) && host.answered == 3);
    bad = s.run("answer_scene", params(R"({"option": 4})"));
    CHECK(!ok(bad) && err(bad).find("3 option") != std::string::npos);
}
// defeat_enemies' hit cylinder reaches an enemy's lock-on point (the Armos's eye, 330 up: d_a_am takes a light arrow only
// there), at least the arrow's own 280, at most 1500
void strike_reach_heights() {
    CHECK(strike_reach::strike_height(380) == 460 && strike_reach::strike_height(100) == 280 && strike_reach::strike_height(9000) == 1500);
    CHECK(strike_reach::strike_height(std::nanf("")) == 280);
}
// marks (editor/marks.h): add (from MCP and the Mark shortcut's pending view), list, get (the picture's full path),
// resolve, view (on the mark's stage only), wait (answers at once outside MCP); the notes as one clean line
void marks_commands() {
    FakeHost host;
    host.marks_folder = (fs::temp_directory_path() / "wwhd_marks_test").string();
    fs::remove_all(host.marks_folder);
    editor::Session s(&host);
    s.add_package("scene-test", "Scene test", "", json(kManifest));
    CHECK(ok(s.run("open_mod", params(R"({"mod": "scene-test"})"))));
    CHECK(!ok(s.run("add_mark", params(R"({"note": "  "})"))));
    Value r = s.run("add_mark", params(R"({"note": "The wall\nhas a gap here"})"));
    CHECK(ok(r) && r.get("result").get("mark").get("id").number == 1 && r.get("result").get("mark").get("note").string() == "The wall has a gap here");
    const std::string dir = host.marks_folder + "/scene-test";
    CHECK(fs::exists(dir + "/marks.json") && fs::exists(dir + "/mark-1.png"));
    CHECK(r.get("result").get("mark").get("picture").string() == (fs::path(dir) / "mark-1.png").string());
    CHECK(!ok(s.run("add_mark", params(R"({"note": "x", "pending": true})"))));  // nothing pending
    host.pending_mark = true;
    r = s.run("add_mark", params(R"({"note": "floating rock", "pending": true})"));
    CHECK(ok(r) && r.get("result").get("mark").get("id").number == 2);
    {
        std::ifstream in(dir + "/mark-2.png", std::ios::binary);
        std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK(data == "\x89PNG pending");
    }
    r = s.run("list_marks", params("{}"));
    CHECK(ok(r) && r.get("result").get("marks").array.size() == 2 && r.get("result").get("marks").array[1].get("note").string() == "floating rock");
    r = s.run("get_mark", params(R"({"id": 1})"));
    const Value& m = r.get("result").get("mark");
    CHECK(ok(r) && m.get("stage").string() == "sea" && m.get("room").number == 11 && m.get("camera").get("fovy").number == 48.5);
    CHECK(m.get("link").get("angle").number == 16384 && m.get("time").string().size() == 20 && m.get("build").string() == "test");
    CHECK(!ok(s.run("get_mark", params(R"({"id": 9})"))) && !ok(s.run("get_mark", params("{}"))));
    r = s.run("resolve_mark", params(R"({"id": 1, "note": "closed the gap with a wall piece"})"));
    CHECK(ok(r) && r.get("result").get("mark").get("resolved").get("note").string() == "closed the gap with a wall piece");
    r = s.run("list_marks", params(R"({"open": true})"));
    CHECK(ok(r) && r.get("result").get("marks").array.size() == 1 && r.get("result").get("marks").array[0].get("id").number == 2);
    r = s.run("wait_marks", params(R"({"after": 1})"));
    CHECK(ok(r) && r.get("result").get("marks").array.size() == 1);
    r = s.run("wait_marks", params(R"({"after": 2})"));
    CHECK(ok(r) && r.get("result").get("marks").array.empty());
    // the view: only on the mark's stage
    CHECK(ok(s.run("view_mark", params(R"({"id": 2})"))) && host.viewed_fovy == 48.5f && host.viewed_eye.y == 1300 && host.viewed_target.z == -201400);
    host.link_place.stage = "M_NewD2";
    Value bad = s.run("view_mark", params(R"({"id": 2})"));
    CHECK(!ok(bad) && err(bad).find("warp there first") != std::string::npos);
    host.link_place.stage = "sea";
    // a fresh session reads the same file
    editor::Session again(&host);
    again.add_package("scene-test", "Scene test", "", json(kManifest));
    CHECK(ok(again.run("list_marks", params(R"({"mod": "scene-test"})"))));
    CHECK(again.run("list_marks", params(R"({"mod": "scene-test"})")).get("result").get("marks").array.size() == 2);
    // check_marks: mark 2 (sea, open) here; 3 on another stage to the background game; resolve 1 first
    host.link_place.stage = "sea";
    host.pending_mark = false;
    CHECK(ok(s.run("add_mark", params(R"({"note": "dungeon door"})"))));  // mark 3, then moved to another stage below
    {
        editor::Value list, stored;
        std::string why;
        CHECK(editor::marks::read(dir, list, why) && list.get("marks").array.size() == 3);
        CHECK(editor::marks::set_field(dir, 3, "stage", editor::Value("M_NewD2"), stored, why) && stored.get("stage").string() == "M_NewD2");
    }
    r = s.run("check_marks", params("{}"));
    CHECK(ok(r) && host.checked_here == std::vector<int>({1, 2}) && host.checked_elsewhere == std::vector<int>({3}));
    CHECK(r.get("result").get("job").string() == "job-1" && r.get("result").get("background").number == 1);
    CHECK(r.get("result").get("summary").string().find("1 unchanged, 0 changed, 1 open, 0 checked in the background game, 0 on other stages (not checked)") == 0);
    r = s.run("check_results", params(R"({"job": "job-1"})"));
    CHECK(ok(r) && !r.get("result").get("done").boolean);
    host.job_done = true;
    r = s.run("check_results", params(R"({"job": "job-1"})"));
    CHECK(ok(r) && r.get("result").get("summary").string() == "0 unchanged, 0 changed, 1 open, 1 checked in the background game, 0 on other stages (not checked)");
    r = s.run("get_mark", params(R"({"id": 2})"));
    CHECK(r.get("result").get("mark").get("last_check").get("state").string() == "open");
    CHECK(!ok(s.run("check_results", params(R"({"job": "job-9"})"))));
    // without the background game: the other stage's mark is not checked
    host.checked_here.clear(), host.checked_elsewhere.clear();
    r = s.run("check_marks", params(R"({"ids": [1, 3], "background": false})"));
    CHECK(ok(r) && host.checked_here == std::vector<int>({1}) && host.checked_elsewhere.empty());
    CHECK(r.get("result").get("summary").string().find("1 on other stages (not checked)") != std::string::npos);
    // accept the latest picture of mark 2; a mark never checked has none
    r = s.run("accept_mark_view", params(R"({"id": 2})"));
    CHECK(ok(r) && r.get("result").get("mark").get("accepted").get("picture").string() == "mark-2-accepted.png" && fs::exists(dir + "/mark-2-accepted.png"));
    host.pending_mark = false;
    CHECK(ok(s.run("add_mark", params(R"({"note": "never checked"})"))));
    CHECK(!ok(s.run("accept_mark_view", params(R"({"id": 4})"))));
    r = s.run("set_mark_checks", params(R"({"after_reload": true, "keep_minutes": 10})"));
    CHECK(ok(r) && host.auto_on && r.get("result").get("keep_minutes").number == 10);
    CHECK(!ok(s.run("set_mark_checks", params(R"({"keep_minutes": 0})"))));
    // the pictures: the score, the sheet
    {
        using editor::marks::Image;
        Image a, b, c;
        a.w = b.w = 32, a.h = b.h = 18;
        a.rgba.assign(32 * 18 * 4, 0), b.rgba.assign(32 * 18 * 4, 255);
        CHECK(editor::marks::diff_score(a, a) == 0 && editor::marks::diff_score(a, b) > 0.99 && editor::marks::diff_score(a, c) == 1);
        const Image sh = editor::marks::sheet({&a, nullptr, &b}, 64, 36);
        CHECK(sh.w == 64 * 3 + 8 && sh.h == 36 && sh.rgba[0] == 0 && sh.rgba[(64 + 4) * 4] == 128 && sh.rgba[(2 * 68) * 4] == 255);
        std::vector<uint8_t> back;
        const uint8_t bytes[] = {0x00, 0xA7, 0xFF};
        CHECK(editor::marks::hex(bytes, 3) == "00a7ff" && editor::marks::unhex("00a7ff", back) && back.size() == 3 && back[1] == 0xA7 && !editor::marks::unhex("0g", back));
        CHECK(editor::marks::check_state(false, 0.5) == "open" && editor::marks::check_state(true, 0.01) == "unchanged" && editor::marks::check_state(true, 0.05) == "changed");
    }
    // agents: background_game passes its action, claim and seconds; views: open, set, snapshot (a file each), close
    r = s.run("background_game", params(R"({"action": "start"})"));
    CHECK(ok(r) && host.bg_action == "start" && r.get("result").get("claim").string() == "c1" && r.get("result").get("claim_seconds").number == 300);
    CHECK(!ok(s.run("background_game", params(R"({"action": "status", "claim": "other"})"))));
    CHECK(ok(s.run("background_game", params(R"({"action": "status", "claim": "c1"})"))) && host.bg_claim == "c1");
    CHECK(!ok(s.run("background_game", params(R"({"action": "start", "seconds": 5})"))));
    r = s.run("open_view", params(R"({"eye": {"x": 0, "y": 100, "z": 500}, "target": {"x": 0, "y": 50, "z": 0}, "fovy": 50, "w": 640, "h": 360})"));
    CHECK(ok(r) && r.get("result").get("id").number == 1);
    CHECK(!ok(s.run("open_view", params(R"({"eye": {"x": 0}, "target": {"x": 0, "y": 0, "z": 0}})"))));
    CHECK(ok(s.run("set_view", params(R"({"id": 1, "fovy": 40})"))));
    r = s.run("snapshot_view", params(R"({"id": 1})"));
    CHECK(ok(r) && r.get("result").get("picture").string().find("view-1-1.png") != std::string::npos && fs::exists(r.get("result").get("picture").string()));
    r = s.run("snapshot_view", params(R"({"id": 1})"));
    CHECK(ok(r) && r.get("result").get("picture").string().find("view-1-2.png") != std::string::npos);
    {
        std::ifstream in(host.shots.back());
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK(text == "png 640x360 fovy 40");
    }
    CHECK(ok(s.run("close_view", params(R"({"id": 1})"))) && !ok(s.run("snapshot_view", params(R"({"id": 1})"))));
    // the background game's Windows parts (run everywhere): quoting as the MSVC runtime reads it back, the environment
    // block, how the manager folder is shared, the Data clone, the test report
    {
        namespace bg = editor::bg_game;
        CHECK(bg::quote_argument("plain") == "\"plain\"");
        CHECK(bg::quote_argument("C:\\Program Files\\wwhd\\") == "\"C:\\Program Files\\wwhd\\\\\"");
        CHECK(bg::quote_argument("say \"hi\"") == "\"say \\\"hi\\\"\"");
        CHECK(bg::quote_argument("a\\\"b") == "\"a\\\\\\\"b\"");
        CHECK(bg::command_line({"wwhd.exe", "--save", "D:\\my saves"}) == "\"wwhd.exe\" \"--save\" \"D:\\my saves\"");
        const std::string block = bg::environment_block({{"b", "2"}, {"A", "1"}, {"C", "x=y"}, {"bad=name", "z"}});
        CHECK(block == std::string("A=1\0b=2\0C=x=y\0\0", 15));
        CHECK(bg::environment_block({}) == std::string("\0\0", 2));
        const auto plan = bg::plan_manager({{"Data", true}, {"Mods", true}, {"profiles.json", false}, {"GuestBuild", true}, {"log.txt", false}}, true);
        CHECK(plan.size() == 5 && plan[0].how == bg::Share::kSkip && plan[1].how == bg::Share::kJunction && plan[2].how == bg::Share::kCopy &&
              plan[3].how == bg::Share::kJunction && plan[4].how == bg::Share::kCopy);
        CHECK(bg::plan_manager({{"Mods", true}}, false)[0].how == bg::Share::kSymlink && std::string(bg::share_name(bg::Share::kJunction)) == "junction");
        const fs::path from = fs::temp_directory_path() / "wwhd_bg_clone_from", to = fs::temp_directory_path() / "wwhd_bg_clone_to";
        fs::remove_all(from), fs::remove_all(to);
        fs::create_directories(from / "story-notebook" / "layout-cache");
        fs::create_directories(from / "editor-marks");
        std::ofstream(from / "story-notebook" / "layout-cache" / "a.szs") << "layout";
        std::ofstream(from / "editor-marks" / "marks.json") << "{}";
        std::ofstream(from / "top.json") << "{}";
        auto res = bg::clone_tree(from, to, true, {"editor-marks"});
        CHECK(res.files == 2 && res.linked + res.copied == 2 && !res.failed && fs::exists(to / "story-notebook" / "layout-cache" / "a.szs") && !fs::exists(to / "editor-marks"));
        res = bg::clone_tree(from, to, false, {"editor-marks"});
        CHECK(res.files == 2 && res.copied == 0);  // kept from the last time
        fs::remove_all(from), fs::remove_all(to);
        const std::string rep = bg::report_text({{"start the game", true, 1200, "pid 42"}, {"ready", false, 90000, "no answer"}});
        CHECK(rep.find("OK         1200 ms  start the game  pid 42") != std::string::npos && rep.find("FAILED") != std::string::npos &&
              rep.find("did not work") != std::string::npos);
        CHECK(bg::report_text({{"start the game", true, 1, ""}}, false).find("Still running") != std::string::npos);
        CHECK(bg::report_text({{"start the game", true, 1, ""}}, true).find("works here") != std::string::npos);
    }
    // the pure parts
    CHECK(editor::marks::clean_note("  a\tb\r\nc  ") == "a b  c");
    CHECK(editor::marks::clean_note(std::string(600, 'x')).size() == editor::marks::kMaxNote);
    CHECK(editor::marks::clean_note(std::string(499, 'x') + "\xC3\xA9").size() == 499);  // not inside a character
    fs::remove_all(host.marks_folder);
}

void play_testing() {
    FakeHost host;
    editor::Session s(&host);
    s.add_package("scene-test", "Scene test", "", json(kManifest));
    CHECK(ok(s.run("press", params(R"({"buttons": ["A", "up"], "frames": 10})"))) && host.pressed == (0x8000u | 0x0200u) && host.press_frames == 10);
    CHECK(ok(s.run("press", params(R"({"stick": {"x": 0, "y": 1}})"))) && host.press_ly == 1 && host.press_frames == 6);
    Value bad = s.run("press", params(R"({"buttons": ["jump"]})"));
    CHECK(!ok(bad) && err(bad).find("A, B, X, Y") != std::string::npos);
    CHECK(!ok(s.run("press", params(R"({"buttons": "A", "frames": 0})"))) && !ok(s.run("press", params(R"({})"))));
    CHECK(!ok(s.run("press", params(R"({"stick": {"x": 2, "y": 0}})"))));
    // touch: a point of the GamePad picture (854 x 480) as a share of the screen, 6 frames unless told
    CHECK(ok(s.run("touch", params(R"({"x": 427, "y": 120})"))) && host.touch_x == 0.5f && host.touch_y == 0.25f && host.touch_frames == 6);
    CHECK(ok(s.run("touch", params(R"({"x": 0, "y": 480, "frames": 30})"))) && host.touch_y == 1.0f && host.touch_frames == 30);
    CHECK(!ok(s.run("touch", params(R"({"x": 855, "y": 0})"))) && !ok(s.run("touch", params(R"({"x": 10})"))));
    CHECK(!ok(s.run("touch", params(R"({"x": 10, "y": 10, "frames": 0})"))));
    host.playing_now = false;
    bad = s.run("walk_to", params(R"({"position": {"x": 1, "y": 2, "z": 3}})"));
    CHECK(!ok(bad) && err(bad).find("start playing first") != std::string::npos);
    host.playing_now = true;
    CHECK(ok(s.run("walk_to", params(R"({"position": {"x": 100, "y": 0, "z": -200}, "within": 80})"))) && host.walked.z == -200 && host.walk_within == 80);
    // what a play test must know, in the replies: a stop (or focus) undoes what happened while playing; a warp while a stage
    // loads or an event runs says so, with when to ask again
    {
        Value st = s.run("stop", params("{}"));
        CHECK(ok(st) && st.get("result").get("note").string().find("are undone") != std::string::npos);
        host.playing_now = true;
        host.warp_refusal = "a stage change is in progress";
        Value w = s.run("warp", params(R"({"stage": "sea", "room": 11, "point": 0})"));
        CHECK(!ok(w) && err(w).find("retry after about 60 frames") != std::string::npos && w.get("retry_after_frames").number == 60);
        host.warp_refusal = "a cutscene or event is running";
        w = s.run("warp", params(R"({"stage": "sea", "room": 11, "point": 0})"));
        CHECK(!ok(w) && err(w).find("stop_scene") != std::string::npos && w.get("retry_after_frames").number == 120);
        host.warp_refusal.clear();
        host.playing_now = true;
    }
    CHECK(!ok(s.run("walk_to", params(R"({"position": {"x": 100, "y": 0, "z": -200}, "within": 5})"))));
    host.playing_now = false;
    CHECK(ok(s.run("give_item", params(R"({"item": "heart_piece"})"))) && host.given == 0x07);
    CHECK(ok(s.run("give_item", params(R"({"item": "small_key"})"))) && host.given == 0x15);
    CHECK(ok(s.run("give_item", params(R"({"item": "boomerang"})"))) && host.given == 0x2D);
    bad = s.run("give_item", params(R"({"item": "master_sword"})"));
    CHECK(!ok(bad) && err(bad).find("small_key, green_rupee") != std::string::npos);
    const Value d = s.run("defeat_enemies", params(R"({"radius": 1500})"));
    CHECK(ok(d) && host.defeat_radius == 1500 && !host.defeat_remove && d.get("result").get("enemies").number == 3);
    CHECK(ok(s.run("defeat_enemies", params(R"({"how": "remove"})"))) && host.defeat_remove && host.defeat_radius == 0);
    CHECK(!ok(s.run("defeat_enemies", params(R"({"how": "explode"})"))));
}
// a camera's field of view over the editor's commands
void camera_fov() {
    FakeHost host;
    editor::Session s(&host);
    s.add_package("scene-test", "Scene test", "", json(kManifest));
    CHECK(ok(s.run("add_scene", params(R"({"id": "wide"})"))));
    CHECK(ok(s.run("add_scene_step", params(R"({"scene": "wide", "type": "camera", "at": 1, "fields": {"fovy": 50}})"))));
    CHECK(step_at(s, "wide", 1).get("fovy").number == 50 && valid(s));
    CHECK(!ok(s.run("edit_scene_step", params(R"({"scene": "wide", "step": 1, "fields": {"fovy": 200}})"))));
    CHECK(ok(s.run("edit_scene_step", params(R"({"scene": "wide", "step": 1, "fields": {"fovy": null}})"))) && !step_at(s, "wide", 1).object.contains("fovy"));
}

// a camera target that eases toward its actor, over the editor's commands
void camera_ease() {
    FakeHost host;
    editor::Session s(&host);
    s.add_package("scene-test", "Scene test", "", json(kManifest));
    CHECK(ok(s.run("add_scene", params(R"({"id": "ease"})"))));
    CHECK(ok(s.run("add_scene_step", params(R"({"scene": "ease", "type": "camera", "at": 1, "fields": {"target": null, "target_actor": "sprite", "target_ease": 0.12}})"))));
    CHECK(near(step_at(s, "ease", 1).get("target_ease").number, 0.12) && valid(s));
    CHECK(!ok(s.run("edit_scene_step", params(R"({"scene": "ease", "step": 1, "fields": {"target_ease": 2}})"))));
}

// a branch step (gap 9 (4)): add_scene_step brings its "on" and "off" steps; the timeline follows "on"
void branch_steps() {
    FakeHost host;
    editor::Session s(&host);
    s.add_package("scene-test", "Scene test", "", json(kManifest));
    CHECK(ok(s.run("add_scene", params(R"({"id": "fork"})"))));
    CHECK(ok(s.run("add_scene_step", params(R"({"scene": "fork", "type": "branch", "at": 1, "fields": {"switch": 3}})"))));
    CHECK(steps(s, "fork") == 4 && step_at(s, "fork", 1).get("type").string() == "branch" && step_at(s, "fork", 1).get("switch").number == 3 &&
          step_at(s, "fork", 1).get("on").string() == "branch-on" && step_at(s, "fork", 3).get("id").string() == "branch-off" && valid(s));
    CHECK(ok(s.run("edit_scene_step", params(R"({"scene": "fork", "step": 1, "fields": {"switch": null, "flag": "met-hoho"}})"))) && valid(s));
    CHECK(!ok(s.run("edit_scene_step", params(R"({"scene": "fork", "step": 1, "fields": {"off": "nowhere"}})"))));
    const Value t = s.run("scene_timeline", params(R"({"scene": "fork"})"));
    CHECK(ok(t) && t.get("result").get("path").array.size() >= 2 && t.get("result").get("path").array[1].number == 2);
}

// a camera aims at a bone of a skinned mod actor (target_joint) and camera_follow follows one (joint), set over the
// editor's commands; a static model's actor or no actor: refused
void joint_targets() {
    FakeHost host;
    editor::Session s(&host);
    s.add_package("scene-test", "Scene test", "", json(kManifest));
    CHECK(ok(s.run("add_scene", params(R"({"id": "close-up"})"))));
    CHECK(ok(s.run("add_scene_step", params(R"({"scene": "close-up", "type": "camera", "at": 1})"))));
    Value r = s.run("edit_scene_step", params(R"({"scene": "close-up", "step": 1, "fields": {"target": null, "target_actor": "sprite", "target_joint": "Head"}})"));
    CHECK(ok(r) && step_at(s, "close-up", 1).get("target_joint").string() == "Head");
    CHECK(!ok(s.run("edit_scene_step", params(R"({"scene": "close-up", "step": 1, "fields": {"target_actor": "guide"}})"))));  // a resident: no bones
    CHECK(ok(s.run("add_scene_step", params(R"({"scene": "close-up", "type": "camera_follow", "at": 2, "fields": {"actor": "sprite", "joint": "Head"}})"))));
    CHECK(step_at(s, "close-up", 2).get("joint").string() == "Head" && valid(s));
}

int main(int argc, char** argv) {
    stage_event_scenes();
    joint_targets();
    camera_fov();
    camera_ease();
    branch_steps();
    scenes_and_steps();
    choices();
    camera_keys_timeline_scrub();
    walking_paths_and_triggers();
    native_version();
    previews();
    copy_paste_remove();
    drag_is_one_undo_step();
    demo_steps();
    demo_actor_out_of_view();
    demo_pickers();
    play_testing();
    marks_commands();
    strike_reach_heights();
    answer_scenes();
    game_music();
    if (argc > 1) docs_table(argv[1]);
    if (g_failures) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::puts("editor scene test: ok");
    return 0;
}
