// SPDX-License-Identifier: MPL-2.0
// The editor's Stages tab (editor_panel.h stages_area): the open mod's stages (docs/mod-stages.md). A new stage from
// a ground model (the wizard: the .glb, the template, a title), each stage's rooms, Rebuild, Warp in and Check
// (the problems as a list), and placing what a stage needs where Link stands: spawns, exits (linked to a place of
// the game or a room of the stage), doors with their lock, chests, enemies, return warps, and, in a room of the
// game, the way in. Every change is a command (editor/commands_stages.cpp): one undo step; Rebuild shows it.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../mods/mod_stages_decor.h"
#include "../mods/mod_stages_drops.h"
#include "editor_panel.h"
#include "imgui.h"
#include "text_entry.h"

namespace editor_ui {
namespace {
const ImVec4 kMuted(0.62f, 0.66f, 0.72f, 1), kHead(0.95f, 0.85f, 0.55f, 1), kWarn(0.95f, 0.75f, 0.35f, 1), kBad(1, 0.45f, 0.4f, 1), kGood(0.5f, 0.9f, 0.55f, 1);
void muted(const std::string& s) {
    ImGui::PushStyleColor(ImGuiCol_Text, kMuted);
    ImGui::TextWrapped("%s", s.c_str());
    ImGui::PopStyleColor();
}
float num(const Value& v, const char* k, float fallback = 0) { return v.get(k).type == Value::Number ? float(v.get(k).number) : fallback; }

struct StagesUi {
    char new_id[33] = "dungeon", new_file[512] = "", new_template[16] = "Cave01", new_title[41] = "";
    char room_file[512] = "";
    char surface_name[65] = "";  // a material to give collision attributes ("surfaces")
    std::string stage;   // the selected stage
    Value problems;      // the last check_stage's problems
    std::string checked;
    Value built;         // the last rebuild's results
    int exit_target = 0, door_room = 1, door_lock = 0, chest_item = 0, enemy = 0;
    float lava_size[2] = {1000, 1000};
    // the puzzle kit: the switch a piece sets or waits for (a name), an AND's inputs (names, comma-separated), a timer
    char sw_name[33] = "door", and_inputs[200] = "", back_switch[33] = "";
    float seconds = 0;
    int chest_rule = 0, torch_style = 0;
    // the game's decorative props and ambient effects: the chosen variant (an index of kDecorVariants), its fields
    int decor = 0;
    float decor_scale = 1, weather_size[2] = {10, 10}, light_brightness = 1;
    int fireflies = 4;
    int pot_drops = 0, decor_drops = 0;  // indices of kDrops
    Value templates;  // list_stage_templates (asked once)
    bool templates_asked = false, sky_only = false, updraft = false;
} U;
const char* const kLocks[] = {"none", "small_key", "boss", "shutter", "enemies", "sealed"};
const char* const kChestRules[] = {"normal", "appears on the switch", "appears when the enemies are defeated", "locked until the switch"};
const char* const kTorchStyles[] = {"stand", "wooden", "wall"};
const char* const kItems[] = {"small_key", "map", "compass", "boss_key", "heart_container"};
const char* const kEnemies[] = {"bokoblin", "chuchu", "keese", "darknut", "armos", "peahat", "wizzrobe"};
// what a pot or a prop that breaks holds (docs/mod-stages.md "What pots hold")
void drops_combo(const char* label, int& chosen) {
    chosen = std::clamp(chosen, 0, int(std::size(mod_stages::kDrops)) - 1);
    ImGui::SetNextItemWidth(130);
    if (ImGui::BeginCombo(label, (std::string("holds: ") + mod_stages::kDrops[chosen].name).c_str())) {
        for (int i = 0; i < int(std::size(mod_stages::kDrops)); ++i) {
            if (ImGui::Selectable(mod_stages::kDrops[i].name, i == chosen)) chosen = i;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", mod_stages::kDrops[i].help);
        }
        ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", mod_stages::kDrops[chosen].help);
}
// a template's facts for its line in the list: "GTower  (1 room, sky, doors: boss knob)"
std::string template_line(const Value& t) {
    std::string out = t.get("stage").string() + "  (" + std::to_string(t.get("rooms").array.size()) + (t.get("rooms").array.size() == 1 ? " room" : " rooms");
    if (t.get("sky").boolean) out += ", sky";
    if (!t.get("doors").array.empty()) {
        out += ", doors:";
        for (const auto& d : t.get("doors").array) out += " " + d.string();
    }
    return out + ")";
}

// the open mod's stages (list_stages, the snapshot's: refreshed once a second)
const Value& stage_list() { return snapshot().stages; }
const Value* selected_stage() {
    for (const auto& s : stage_list().get("stages").array)
        if (s.get("id").string() == U.stage) return &s;
    return nullptr;
}
void place(const char* what, Value p) {
    p["stage"] = U.stage;
    p["what"] = what;
    command("place_in_stage", p, nullptr);
}
}  // namespace

void stages_area(const Value& m) {
    ImGui::TextColored(kHead, "Stages");
    muted("Caves and dungeons from your own room models.");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Each room is a .glb with named materials (floor, wall, ...) and UVs, drawn with the materials of a\n"
                          "room of the game. Change, Rebuild, Warp in, look.");
    // ---- the wizard
    if (ImGui::CollapsingHeader("New stage", m.get("stages").array.empty() ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
        ImGui::SetNextItemWidth(160);
        text_entry::field("Id##new_stage", U.new_id, sizeof U.new_id, 0, "dungeon");
        ImGui::SetNextItemWidth(-FLT_MIN);
        text_entry::field("##new_stage_file", U.new_file, sizeof U.new_file, 0, "the first room's .glb (a full path)");
        ImGui::SetNextItemWidth(160);
        if (!U.templates_asked) {
            U.templates_asked = true;
            command("list_stage_templates", Value(), [](const Value& r) { U.templates = r.get("result").get("templates"); });
        }
        if (ImGui::BeginCombo("Template##new_stage", U.new_template, ImGuiComboFlags_HeightLarge)) {
            ImGui::Checkbox("Only stages with a sky", &U.sky_only);
            for (const auto& t : U.templates.array) {
                if (U.sky_only && !t.get("sky").boolean) continue;
                const std::string name = t.get("stage").string();
                if (ImGui::Selectable((template_line(t) + "##" + name).c_str(), name == U.new_template))
                    std::snprintf(U.new_template, sizeof U.new_template, "%s", name.c_str());
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(200);
        text_entry::field("Map title##new_stage", U.new_title, sizeof U.new_title, 0, "(no map)");
        muted("The template gives the light, the camera, the doors and the kit room (its materials). With a map title the "
              "stage has a dungeon map.");
        ImGui::BeginDisabled(!*U.new_id || !*U.new_file);
        if (ImGui::Button("Create, build and warp in")) {
            Value imp;
            imp["file"] = std::string(U.new_file);
            imp["confirm"] = true;
            const std::string id = U.new_id, tmpl = U.new_template, title = U.new_title;
            command("import_ground", imp, [id, tmpl, title](const Value& r) {
                if (!r.get("ok").boolean) return;
                Value add;
                add["id"] = id;
                add["ground"] = r.get("result").get("ground");
                add["template"] = tmpl;
                if (!title.empty()) add["title"] = title;
                command("add_stage", add, [id](const Value& a) {
                    if (!a.get("ok").boolean) return;
                    U.stage = id;
                    Value b;
                    b["stage"] = id;
                    command("rebuild_stage", b, [id](const Value& built) {
                        U.built = built.get("result");
                       
                        Value w;
                        w["stage"] = "stage:" + snapshot().open + "/" + id;
                        w["room"] = 0;
                        w["point"] = 0;
                        command("warp", w);
                    });
                });
            });
        }
        ImGui::EndDisabled();
    }
    // ---- the stages
    const auto& stages = stage_list().get("stages").array;
    if (stages.empty()) {
        muted("The mod has no stage yet.");
        return;
    }
    if (!selected_stage()) U.stage = stages.front().get("id").string();  // none yet, or one of another mod
    ImGui::Separator();
    for (const auto& s : stages) {
        const std::string id = s.get("id").string();
        std::string label = id + (s.get("built").boolean ? "" : "  (not built)");
        if (ImGui::Selectable((label + "##stage").c_str(), id == U.stage)) U.stage = id;
    }
    const Value* s = selected_stage();
    if (!s) return;
    ImGui::Separator();
    if (ImGui::Button("Rebuild")) {
        Value p;
        p["stage"] = U.stage;
        command("rebuild_stage", p, [](const Value& r) { U.built = r.get("result"); });
    }
    ImGui::SameLine();
    if (ImGui::Button("Warp in")) {
        Value p;
        p["stage"] = "stage:" + snapshot().open + "/" + U.stage;
        p["room"] = 0;
        const auto& rooms = s->get("rooms").array;
        p["point"] = rooms.empty() || rooms[0].get("spawns").array.empty() ? 0.0 : rooms[0].get("spawns").array[0].number;
        command("warp", p);
    }
    ImGui::SameLine();
    if (ImGui::Button("Check")) {
        Value p;
        p["stage"] = U.stage;
        U.checked = U.stage;
        command("check_stage", p, [](const Value& r) { U.problems = r.get("result").get("problems"); });
    }
    for (const auto& b : U.built.get("stages").array) {
        if (b.get("id").string() != U.stage) continue;
        if (b.get("ok").boolean) ImGui::TextColored(kGood, "Built: %d rooms", int(num(b, "rooms")));
        else ImGui::TextColored(kBad, "Not built: %s", b.get("problem").string().c_str());
        for (const auto& n : b.get("notes").array) muted(n.string());
    }
    if (U.checked == U.stage) {
        if (U.problems.array.empty()) ImGui::TextColored(kGood, "No problems.");
        for (const auto& pr : U.problems.array) {
            ImGui::PushStyleColor(ImGuiCol_Text, pr.get("severity").string() == "error" ? kBad : kWarn);
            ImGui::TextWrapped("%s", pr.get("message").string().c_str());
            ImGui::PopStyleColor();
        }
    }
    // ---- its rooms
    ImGui::Spacing();
    ImGui::TextColored(kHead, "Rooms");
    for (const auto& r : s->get("rooms").array)
        ImGui::BulletText("room %d: %s (kit %s, %dF, %d exits, %d actors)", int(num(r, "room")), r.get("ground").string().c_str(), r.get("kit").string().c_str(),
                          int(num(r, "floor", 1)), int(num(r, "exits")), int(num(r, "actors")));
    // the game's collision attributes of a room's materials ("surfaces", mod_stages_surfaces.h): the wall code (a wall or
    // roof edge Link doesn't grab: no_grab), the camera passing through, shadows; the rest through set_stage_field
    for (const auto& r : s->get("rooms").array) {
        if (r.get("ground").string() == "kit") continue;
        const int room = int(num(r, "room"));
        if (!ImGui::TreeNode(("Surfaces of room " + std::to_string(room) + "##surfaces" + std::to_string(room)).c_str())) continue;
        std::vector<std::string> names;
        for (const auto& n : r.get("materials").array) names.push_back(n.string());
        for (const auto& [k, v] : r.get("surfaces").object)
            if (std::find(names.begin(), names.end(), k) == names.end()) names.push_back(k);
        const auto set = [&](const std::string& material, const Value& value) {
            Value p;
            p["stage"] = U.stage;
            p["field"] = "rooms/" + std::to_string(room) + "/surfaces/" + material;
            p["value"] = value;
            command("set_stage_field", p, nullptr);
        };
        static const char* const kWalls[] = {"normal", "climb", "no_grab", "ladder"};
        for (const auto& name : names) {
            const Value& cur = r.get("surfaces").get(name);
            ImGui::PushID(name.c_str());
            ImGui::TextUnformatted(name.c_str());
            ImGui::SameLine(160);
            const std::string wall = cur.get("wall").type == Value::String ? cur.get("wall").string() : cur.get("wall").type == Value::Number ? std::to_string(int(cur.get("wall").number)) : "normal";
            ImGui::SetNextItemWidth(110);
            if (ImGui::BeginCombo("Wall", wall.c_str())) {
                for (const char* w : kWalls)
                    if (ImGui::Selectable(w, wall == w)) {
                        Value v = cur.type == Value::Object ? cur : Value();
                        v.type = Value::Object;
                        if (std::string(w) == "normal") v.object.erase("wall");
                        else v["wall"] = std::string(w);
                        set(name, v.object.empty() ? Value() : v);
                    }
                ImGui::EndCombo();
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("no_grab: Link doesn't grab or hang from the edge (a low roof he walks on but can't climb from)");
            ImGui::SameLine();
            bool camera = false;
            for (const auto& x : cur.get("pass").array) camera |= x.string() == "camera";
            if (ImGui::Checkbox("Camera passes", &camera)) {
                Value v = cur.type == Value::Object ? cur : Value();
                v.type = Value::Object;
                Value pass;
                pass.type = Value::Array;
                for (const auto& x : cur.get("pass").array) if (x.string() != "camera") pass.array.push_back(x);
                if (camera) pass.array.push_back(Value("camera"));
                if (pass.array.empty()) v.object.erase("pass");
                else v["pass"] = pass;
                set(name, v.object.empty() ? Value() : v);
            }
            ImGui::SameLine();
            bool shadows = cur.get("shadows").type != Value::Bool || cur.get("shadows").boolean;
            if (ImGui::Checkbox("Shadows", &shadows)) {
                Value v = cur.type == Value::Object ? cur : Value();
                v.type = Value::Object;
                if (shadows) v.object.erase("shadows");
                else v["shadows"] = false;
                set(name, v.object.empty() ? Value() : v);
            }
            ImGui::PopID();
        }
        ImGui::SetNextItemWidth(160);
        text_entry::field("##surface_name", U.surface_name, sizeof U.surface_name, 0, "a material (col_wall, roof, ...)");
        ImGui::SameLine();
        ImGui::BeginDisabled(!*U.surface_name);
        if (ImGui::Button("No ledge grab")) {
            Value v;
            v["wall"] = "no_grab";
            set(U.surface_name, v);
            U.surface_name[0] = 0;
        }
        ImGui::EndDisabled();
        muted("Rebuild to see a change in the game.");
        ImGui::TreePop();
    }
    const ImGuiStyle& st = ImGui::GetStyle();
    ImGui::SetNextItemWidth(-(ImGui::CalcTextSize("Add room").x + st.FramePadding.x * 2 + st.ItemSpacing.x));
    text_entry::field("##room_file", U.room_file, sizeof U.room_file, 0, "another room's .glb (a full path)");
    ImGui::SameLine();
    ImGui::BeginDisabled(!*U.room_file);
    if (ImGui::Button("Add room")) {
        Value imp;
        imp["file"] = std::string(U.room_file);
        imp["confirm"] = true;
        const std::string stage = U.stage;
        command("import_ground", imp, [stage](const Value& r) {
            if (!r.get("ok").boolean) return;
            Value add;
            add["stage"] = stage;
            add["ground"] = r.get("result").get("ground");
            command("add_room", add, nullptr);
        });
    }
    ImGui::EndDisabled();
    // ---- placing where Link stands
    ImGui::Spacing();
    ImGui::TextColored(kHead, "Where Link stands");
    const Value& link = snapshot().state.get("link");
    std::string here;
    for (const auto& x : stages)
        if (x.get("game_name").string() == link.get("stage").string()) here = x.get("id").string();
    if (here != U.stage) {
        muted(here.empty() ? "Link is in a room of the game: the way into the stage goes here." : "Link is in stage " + here + ".");
        if (here.empty() && link.get("valid").boolean) {
            ImGui::Checkbox("An updraft (the wind lifts Link first)", &U.updraft);
            if (ImGui::Button("Entry here (the way into room 0)")) {
                Value p;
                if (U.updraft) p["style"] = "updraft";
                place("entry", p);
            }
        }
        muted("Warp in to place spawns, exits, doors, chests and enemies.");
        return;
    }
    if (ImGui::Button("Spawn here")) place("spawn", Value());
    ImGui::SameLine();
    if (ImGui::Button("Return warp here")) place("warp", Value());
    // an exit: to the stage's entrance, to a room of the stage
    std::vector<std::pair<std::string, Value>> targets;
    {
        // out: the stage's entrance (the place of the game a save made inside continues at)
        for (const auto& ms : m.get("stages").array)
            if (ms.get("id").string() == U.stage && ms.get("entrance").type == Value::Object) {
                const Value& to = ms.get("entrance");
                targets.push_back({"out: " + to.get("stage").string() + " room " + std::to_string(int(num(to, "room"))) + ", point " +
                                       std::to_string(int(num(to, "point"))),
                                   to});
            }
        for (const auto& r : s->get("rooms").array)
            for (const auto& sp : r.get("spawns").array) {
                Value t;
                t["room"] = r.get("room"), t["point"] = sp;
                targets.push_back({"room " + std::to_string(int(num(r, "room"))) + ", spawn " + std::to_string(int(sp.number)), t});
            }
    }
    if (targets.empty()) return;
    if (U.exit_target >= int(targets.size())) U.exit_target = 0;
    ImGui::SetNextItemWidth(280);
    if (ImGui::BeginCombo("##exit_to", targets[size_t(U.exit_target)].first.c_str())) {
        for (size_t i = 0; i < targets.size(); ++i)
            if (ImGui::Selectable(targets[i].first.c_str(), int(i) == U.exit_target)) U.exit_target = int(i);
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button("Exit here")) {
        Value p;
        p["to"] = targets[size_t(U.exit_target)].second;
        place("exit", p);
    }
    // a door to another room, with its lock
    ImGui::SetNextItemWidth(80);
    ImGui::InputInt("##door_room", &U.door_room);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120);
    ImGui::Combo("##door_lock", &U.door_lock, kLocks, 6);
    ImGui::SameLine();
    if (ImGui::Button("Door here (to that room)")) {
        Value p;
        p["to_room"] = U.door_room;
        p["lock"] = kLocks[U.door_lock];
        if (U.door_lock == 3) p["switch"] = std::string(U.sw_name);
        if (U.back_switch[0]) p["back_switch"] = std::string(U.back_switch);
        place("door", p);
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("shutter: bars until the switch below is on; enemies: bars on this room's side until its enemies are defeated;\n"
                          "sealed (to this room's own number): bars for good. Back bars: the other side stays barred until that switch is on");
    ImGui::SetNextItemWidth(140);
    text_entry::field("Back bars switch", U.back_switch, sizeof U.back_switch, 0, "(none)");
    ImGui::SetNextItemWidth(120);
    ImGui::Combo("##chest_item", &U.chest_item, kItems, 5);
    ImGui::SameLine();
    ImGui::SameLine();
    ImGui::SetNextItemWidth(150);
    ImGui::Combo("##chest_rule", &U.chest_rule, kChestRules, 4);
    ImGui::SameLine();
    if (ImGui::Button("Chest ahead")) {
        Value p;
        p["item"] = kItems[U.chest_item];
        if (U.chest_rule == 1) p["appears_on_switch"] = std::string(U.sw_name);
        if (U.chest_rule == 2) p["appears_when_enemies_dead"] = true;
        if (U.chest_rule == 3) p["locked_until_switch"] = std::string(U.sw_name);
        place("chest", p);
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(110);
    ImGui::Combo("##enemy", &U.enemy, kEnemies, int(std::size(kEnemies)));
    ImGui::SameLine();
    if (ImGui::Button("Enemy ahead")) {
        Value p;
        p["actor"] = kEnemies[U.enemy];
        place("enemy", p);
    }
    ImGui::SameLine();
    if (ImGui::Button("Searchlight above")) {  // the Forsaken Fortress's searchlight, 25 m up; it sets the Switch when it finds Link
        Value p;
        p["actor"] = "searchlight";
        p["sets"] = std::string(U.sw_name);
        place("enemy", p);
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("The Forsaken Fortress's searchlight 25 m above you (move it onto a tower). It turns the Switch above on when it\n"
                          "finds Link; or give it \"caught\" (a spawn point) in its fields to catch him as the fortress does.\n"
                          "Its spot sweeps a path (path points in its fields) at night, 16:00 to 4:00.");
    ImGui::SameLine();
    if (ImGui::Button("Pot ahead")) {
        Value p;
        if (U.pot_drops) p["drops"] = std::string(mod_stages::kDrops[U.pot_drops].name);
        place("pot", p);
    }
    ImGui::SameLine();
    drops_combo("##pot_drops", U.pot_drops);
    // the puzzle kit: switches set U.sw_name, an AND waits for the listed names and sets U.sw_name
    ImGui::TextColored(kHead, "Switches and puzzles");
    ImGui::SetNextItemWidth(140);
    text_entry::field("Switch", U.sw_name, sizeof U.sw_name, 0, "a switch name");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("The switch a piece sets (or a door, chest or fire waits for): a name; the port gives it a number");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(90);
    ImGui::DragFloat("Seconds", &U.seconds, 0.5f, 0, 84, "%.1f");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("0: stays on. A crystal switch or torch with seconds goes off again (unless the AND it feeds is done)");
    auto piece = [&](const char* label, const char* what, bool sets) {
        if (!ImGui::Button(label)) return;
        Value p;
        if (sets) p["sets"] = std::string(U.sw_name);
        if (sets && U.seconds > 0 && (std::string(what) == "crystal_switch" || std::string(what) == "torch")) p["seconds"] = double(U.seconds);
        if (std::string(what) == "torch") p["style"] = kTorchStyles[U.torch_style];
        place(what, p);
    };
    piece("Crystal switch ahead", "crystal_switch", true);
    ImGui::SameLine();
    piece("Floor switch ahead", "floor_switch", true);
    ImGui::SameLine();
    piece("Area switch here", "area_switch", true);
    ImGui::SameLine();
    piece("Enemies-dead switch here", "enemies_dead_switch", true);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("The game's ALLdie: it sets the Switch once the room's enemies are defeated (a \"group\" in the manifest: only those)");
    ImGui::SetNextItemWidth(90);
    ImGui::Combo("##torch_style", &U.torch_style, kTorchStyles, 3);
    ImGui::SameLine();
    piece("Torch ahead (sets the switch)", "torch", true);
    ImGui::SameLine();
    piece("Lit torch ahead", "torch", false);
    ImGui::SetNextItemWidth(200);
    text_entry::field("AND inputs", U.and_inputs, sizeof U.and_inputs, 0, "torch-a, crystal-b");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("The switches the AND waits for, by name, comma-separated; it sets the Switch above");
    ImGui::SameLine();
    if (ImGui::Button("AND here")) {
        Value p, in;
        in.type = Value::Array;
        std::string cur;
        for (const char* c = U.and_inputs;; ++c) {
            if (*c == ',' || *c == 0) {
                if (!cur.empty()) in.array.push_back(Value(cur));
                cur.clear();
                if (!*c) break;
            } else if (*c != ' ')
                cur += *c;
        }
        p["inputs"] = in;
        p["sets"] = std::string(U.sw_name);
        place("and_switch", p);
    }
    // the moving platforms and traps (docs/mod-stages.md "Moving platforms and traps"): driven by the Switch above
    ImGui::TextColored(kHead, "Moving platforms and traps");
    auto driven = [&](const char* label, const char* what, const char* tip) {
        if (ImGui::Button(label)) {
            Value p;
            if (std::strcmp(what, "moving_platform") && std::strcmp(what, "blade_trap") && std::strcmp(what, "beamos")) p["switch"] = std::string(U.sw_name);
            place(what, p);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
    };
    driven("Moving platform here", "moving_platform", "The Tower of the Gods' platform: back and forth 5 m ahead of Link, 2 m/s (its path and speed: the manifest)");
    ImGui::SameLine();
    driven("Elevator here", "elevator", "The Wind Temple's lift: rises 7.5 m while the Switch is on");
    ImGui::SameLine();
    driven("Rotating floor here", "rotating_platform", "The Wind Temple's grate: a quarter turn each time the Switch changes");
    driven("Floor spikes here", "floor_spikes", "One 1.5 m tile of the Wind Temple's spikes: up until the Switch is on");
    ImGui::SameLine();
    driven("Spike wall here", "spike_wall", "The Forsaken Fortress' spike wall: rises 3 m while the Switch is on");
    ImGui::SameLine();
    driven("Blade trap ahead", "blade_trap", "The Wind Temple's Blade Trap: rushes 12 m across Link's way when he comes in front");
    ImGui::SameLine();
    driven("Beamos ahead", "beamos", "The Tower of the Gods' Beamos: its laser fires at Link in sight (7 m)");
    // the gates with the game's camera shot (docs/mod-stages.md "Gates and camera shots"): they open on the Switch above
    ImGui::TextColored(kHead, "Gates (open on the Switch, with a camera shot)");
    auto gate = [&](const char* label, const char* what, const char* variant, const char* tip) {
        if (ImGui::Button(label)) {
            Value p;
            p["switch"] = std::string(U.sw_name);
            if (variant) p["variant"] = variant;
            place(what, p);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
    };
    gate("Shutter", "shutter", "tower", "The Tower of the Gods' double shutter, 3 m ahead facing you; it opens once");
    ImGui::SameLine();
    gate("Small shutter", "shutter", "wind", "The Wind Temple's small shutter; it closes again when the switch goes off");
    ImGui::SameLine();
    gate("Rising shutter", "shutter", "earth", "The Earth Temple's shutter, which rises 3.5 m; it closes again when the switch goes off");
    ImGui::SameLine();
    if (ImGui::Button("Arena shutter")) {  // the Earth Temple's way: no switch, the room's enemies
        Value p;
        p["variant"] = "earth";
        p["opens_when_enemies_dead"] = true;
        place("shutter", p);
    }
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("The Earth Temple's rising shutter, 3 m ahead facing you: shut while this room has enemies (sleeping Armos count),\n"
                          "it rises with its camera shot when the last is defeated. No switch.");
    gate("Big gate", "big_gate", nullptr, "The Tower of the Gods' iron gate (19 m wide), which sinks into the floor");
    ImGui::SameLine();
    gate("Drop ladder", "drop_ladder", nullptr, "A 6 m ladder that drops to the floor below it (\"length_m\" in the manifest)");
    ImGui::SameLine();
    gate("Rising stairs", "rising_stairs", nullptr, "The Earth Temple's spiral of 15 steps rising 4 m");
    ImGui::SameLine();
    gate("Light bridge", "light_bridge", nullptr, "The Tower of the Gods' light bridge (its shot plays once per save file)");
    ImGui::TextColored(kHead, "Decoration");
    if (ImGui::Button("Fire ahead")) place("fire", Value());
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("The game's pedestal fire (it burns Link)");
    ImGui::SameLine();
    if (ImGui::Button("Lava flame ahead")) place("lava_flame", Value());
    ImGui::SameLine();
    if (ImGui::Button("Light here")) {
        Value p;
        if (U.light_brightness != 1) p["brightness"] = double(U.light_brightness);
        place("light", p);
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(90);
    ImGui::DragFloat("Brightness", &U.light_brightness, 0.05f, 0.5f, 3, "%.2f");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("The light's strength (1 the torches'); its colour is always the torches' warm one");
    // the game's props and ambient effects (docs/mod-stages.md "Decorations and ambient effects")
    {
        constexpr int kCount = int(sizeof mod_stages::kDecorVariants / sizeof mod_stages::kDecorVariants[0]);
        U.decor = std::clamp(U.decor, 0, kCount - 1);
        const mod_stages::DecorVariant& d = mod_stages::kDecorVariants[U.decor];
        ImGui::SetNextItemWidth(220);
        if (ImGui::BeginCombo("##decor", (std::string(d.kind) + ": " + d.label).c_str())) {
            for (int i = 0; i < kCount; ++i) {
                const auto& v = mod_stages::kDecorVariants[i];
                if (ImGui::Selectable((std::string(v.kind) + ": " + v.label).c_str(), i == U.decor)) U.decor = i;
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", v.help);
            }
            ImGui::EndCombo();
        }
        const bool ambient = std::string(d.kind) == "ambient";
        const bool weather = ambient && mod_stages::decor_weather(d.variant);
        if (d.scale_max > 0 && !weather) {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(90);
            U.decor_scale = std::clamp(U.decor_scale, float(d.scale_min), float(d.scale_max));
            ImGui::DragFloat("Size", &U.decor_scale, 0.05f, float(d.scale_min), float(d.scale_max), "%.2f");
        }
        if (weather) {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(140);
            ImGui::DragFloat2("Radius, height (m)", U.weather_size, 0.5f, 1, 120, "%.0f");
        }
        const bool holds = mod_stages::can_hold(d.kind, d.variant);
        if (holds) {
            ImGui::SameLine();
            drops_combo("##decor_drops", U.decor_drops);
        }
        if (std::string(d.variant) == "fireflies") {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(90);
            ImGui::SliderInt("Count", &U.fireflies, 1, 16);
        }
        ImGui::SameLine();
        if (ImGui::Button(ambient ? "Effect here" : "Prop ahead")) {
            Value p;
            p["variant"] = std::string(d.variant);
            if (d.scale_max > 0 && !weather && std::fabs(U.decor_scale - 1) > 0.001f) p["scale"] = std::round(double(U.decor_scale) * 10) / 10;
            if (weather) p["radius_m"] = std::round(double(U.weather_size[0])), p["height_m"] = std::round(double(U.weather_size[1]));
            if (std::string(d.variant) == "fireflies") p["count"] = double(U.fireflies);
            if (holds && U.decor_drops) p["drops"] = std::string(mod_stages::kDrops[U.decor_drops].name);
            place(d.kind, p);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", d.help);
    }
    // the game's lava floor at Link's feet (its size: the fields, or the corner handle in the picture) and its heat haze
    ImGui::SetNextItemWidth(160);
    ImGui::DragFloat2("Lava size (x, z)", U.lava_size, 10, 100, 25500, "%.0f");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("The area of the game's lava floor, in game units (100 per metre)");
    if (ImGui::Button("Lava floor here")) {
        Value p;
        p["size"]["x"] = double(int(U.lava_size[0])), p["size"]["z"] = double(int(U.lava_size[1]));
        place("lava", p);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("The game's moving lava, its surface at Link's feet: give the room's model a col_lava surface there");
    ImGui::SameLine();
    if (ImGui::Button("Heat shimmer here")) place("heat_shimmer", Value());
    // the selected lava floor (its handle in the picture): its size
    {
        std::string st, field;
        if (stage_item(st, field) && st == U.stage && field.size() > 9 && field.compare(field.size() - 9, 9, "/position") == 0) {
            const std::string base = field.substr(0, field.size() - 9);
            const Value* item = nullptr;
            for (const auto& ms : m.get("stages").array)
                if (ms.get("id").string() == st) {
                    const Value* at = &ms;
                    size_t from = 0;
                    while (at && from <= base.size()) {
                        const size_t end = base.find('/', from);
                        const std::string k = base.substr(from, end == std::string::npos ? std::string::npos : end - from);
                        if (at->type == Value::Array) {
                            const size_t n = size_t(std::atoi(k.c_str()));
                            at = n < at->array.size() ? &at->array[n] : nullptr;
                        } else
                            at = at->get(k).type == Value::Null ? nullptr : &at->get(k);
                        if (end == std::string::npos) break;
                        from = end + 1;
                    }
                    item = at;
                }
            if (item && item->get("actor").string() == "lava") {
                ImGui::TextColored(kHead, "Lava floor %s", item->get("id").string().c_str());
                float size[2] = {num(item->get("size"), "x", 1000), num(item->get("size"), "z", 1000)};
                ImGui::SetNextItemWidth(160);
                ImGui::DragFloat2("Size (x, z)", size, 10, 100, 25500, "%.0f");
                if (ImGui::IsItemDeactivatedAfterEdit()) {
                    Value p;
                    p["stage"] = st, p["field"] = base + "/size";
                    p["value"]["x"] = double(int(size[0])), p["value"]["z"] = double(int(size[1]));
                    command("set_stage_field", p, nullptr);
                }
                if (ImGui::Button("Remove this lava floor")) {
                    Value p;
                    p["stage"] = st, p["field"] = base, p["value"] = Value();
                    command("set_stage_field", p, nullptr);
                }
            }
        }
    }
    muted("An exit's box is 4 m wide around where Link stands: walking onto its floor takes him to the target. The picture shows the stage's spawns (green), exits (blue), doors (orange), chests (yellow) and warps (purple). "
          "Rebuild to see a change in the game.");
}

}  // namespace editor_ui
