// SPDX-License-Identifier: MPL-2.0
// Mod stages: the cutscenes a stage's own code plays, for the editor (list_scenes, get_scene, preview_scene). They
// are not the package's data scenes: the game's actors order them from the stage's event list when their switch
// changes (fopAcM_orderOtherEventId, as the game's gates do) and the game's event manager plays them. The port writes
// them into the stage (mod_stages_events.h, stage_events.py): a gate's camera shot (with the gate's own OPEN/CLOSE cut
// for the shutters), a room's water shot, a crystal switch's shot. Pure code, unit-tested in mod_stages_test.cpp.
#pragma once
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "mod_json.h"
#include "mod_stages_events.h"
#include "mod_stages_manifest.h"

namespace mod_stages {

inline std::string stage_scene_id(const std::string& stage, const std::string& event) { return "stage:" + stage + "/" + event; }

// One of a stage's code-ordered shots: what orders it, its camera in the world, how long it holds, its cuts, and how
// the editor previews it (`switch`: the stage switch that makes the game's actor order it; -1: it can't be previewed
// that way, `why_not` says so).
struct StageScene {
    std::string id, stage, event, kind, actor_id, actor_kind, room_label;
    unsigned room = 0;
    std::array<double, 3> eye{}, target{};
    double move_seconds = 0, hold_seconds = 0;
    std::vector<std::string> cuts;
    int preview_switch = -1;
    std::string why_not;
};

inline std::vector<StageScene> stage_scenes(const Stage& s) {
    std::vector<StageScene> out;
    const double move = double(kCameraFrames) / 30.0;
    const GatePlan plan = gate_plan(s);
    for (const auto& e : plan.events) {
        const auto& room = s.rooms[e.room];
        const auto& a = room.actors[e.actor];
        const std::array<double, 3> at = {a.position.x, a.position.y, a.position.z};
        StageScene sc;
        sc.stage = s.id, sc.event = e.name, sc.id = stage_scene_id(s.id, e.name), sc.kind = "gate";
        sc.actor_id = a.id, sc.actor_kind = a.actor, sc.room = room.room;
        sc.eye = from_gate_frame(e.shot.eye, at, a.angle), sc.target = from_gate_frame(e.shot.center, at, a.angle);
        sc.move_seconds = move, sc.hold_seconds = e.shot.hold / 30.0;
        sc.cuts.push_back("the camera moves to the shot (" + std::to_string(kCameraFrames) + " frames), Link waits");
        for (const auto& act : e.actions) sc.cuts.push_back("the " + a.actor + "'s own " + act + " cut (" + e.staff + ")");
        for (const auto& d : e.dummies) sc.cuts.push_back(d + " runs during it");
        sc.cuts.push_back("the shot holds, then the game's camera returns to Link");
        if (a.gate.sw.value != 0xFF) sc.preview_switch = int(a.gate.sw.value);
        else sc.why_not = a.gate.enemies ? "it plays when the room's last enemy falls" : "its gate has no switch";
        out.push_back(sc);
    }
    for (const auto& room : s.rooms) {
        if (!room.water.given || !room.water.has_camera) continue;
        StageScene sc;
        sc.stage = s.id, sc.event = water_event_name(room.room), sc.id = stage_scene_id(s.id, sc.event), sc.kind = "water";
        sc.actor_kind = "water", sc.room = room.room;
        sc.eye = room.water.camera_position, sc.target = room.water.camera_target;
        sc.move_seconds = move, sc.hold_seconds = room.water.seconds;
        sc.cuts = {"the camera moves to the shot, Link waits", "the room's water moves to its level", "the shot holds, then the game's camera returns to Link"};
        if (room.water.sw.value != 0xFF) sc.preview_switch = int(room.water.sw.value);
        out.push_back(sc);
    }
    unsigned crystals = 0;
    for (const auto& room : s.rooms)
        for (const auto& a : room.actors) {
            if (!a.puzzle.camera.given) continue;
            StageScene sc;
            sc.stage = s.id, sc.event = crystal_event_name(crystals++), sc.id = stage_scene_id(s.id, sc.event), sc.kind = "crystal_switch";
            sc.actor_id = a.id, sc.actor_kind = a.actor, sc.room = room.room;
            sc.eye = a.puzzle.camera.position, sc.target = a.puzzle.camera.target;
            sc.move_seconds = move, sc.hold_seconds = a.puzzle.camera.seconds;
            sc.cuts = {"the camera moves to the shot, Link waits", "the crystal turns on (its own CHANGE cut, SWITCH)", "the shot holds, then the game's camera returns to Link"};
            sc.why_not = "it plays when Link strikes the crystal";
            out.push_back(sc);
        }
    return out;
}

inline mods::json::Value stage_scene_value(const StageScene& sc, bool full) {
    using mods::json::Value;
    auto vec = [](const std::array<double, 3>& v) {
        Value p;
        p["x"] = std::round(v[0] * 10) / 10, p["y"] = std::round(v[1] * 10) / 10, p["z"] = std::round(v[2] * 10) / 10;
        return p;
    };
    Value v;
    v["id"] = sc.id;
    v["source"] = "stage_event";
    v["stage"] = sc.stage;
    v["event"] = sc.event;
    v["kind"] = sc.kind;
    v["room"] = double(sc.room);
    Value& by = v["ordered_by"];
    by["actor"] = sc.actor_kind;
    if (!sc.actor_id.empty()) by["id"] = sc.actor_id;
    v["steps"] = double(sc.cuts.size());
    v["previewable"] = sc.preview_switch >= 0;
    if (!full) return v;
    v["camera"]["eye"] = vec(sc.eye);
    v["camera"]["target"] = vec(sc.target);
    v["move_seconds"] = sc.move_seconds;
    v["hold_seconds"] = std::round(sc.hold_seconds * 100) / 100;
    v["cuts"].type = Value::Array;
    for (const auto& c : sc.cuts) v["cuts"].array.push_back(Value(c));
    if (sc.preview_switch >= 0) v["preview"] = "preview_scene turns stage switch " + std::to_string(sc.preview_switch) + " on (test mode, Link in the stage): the game's own actor orders it";
    else v["preview"] = "not previewable from the editor: " + sc.why_not;
    v["read_only"] = true;
    return v;
}

}  // namespace mod_stages
