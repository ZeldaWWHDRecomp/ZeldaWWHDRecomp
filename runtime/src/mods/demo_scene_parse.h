// SPDX-License-Identifier: MPL-2.0
// demo_scene::parse (included by demo_scene.h): header-only, so every target that reads mod manifests
// (story_world_manifest.h) checks demo steps without linking the STB writer.
#pragma once
#include "text_size.h"
#include <algorithm>
#include <cmath>
#include <set>

namespace demo_scene {
namespace parse_detail {
using mods::json::Value;
inline bool fail(std::string& why, const std::string& text) { why = text; return false; }
inline bool keys_only(const Value& v, std::initializer_list<const char*> allowed) {
    if (v.type != Value::Object) return false;
    for (const auto& [key, value] : v.object) {
        bool found = false;
        for (const char* a : allowed) found |= key == a;
        if (!found) return false;
    }
    return true;
}
inline bool integer(const Value& v, double lo, double hi, uint32_t& out) {
    if (v.type != Value::Number || !std::isfinite(v.number) || v.number < lo || v.number > hi || std::floor(v.number) != v.number) return false;
    out = uint32_t(v.number);
    return true;
}
inline bool real(const Value& v, double lo, double hi, float& out) {
    if (v.type != Value::Number || !std::isfinite(v.number) || v.number < lo || v.number > hi) return false;
    out = float(v.number);
    return true;
}
inline bool vec(const Value& v, Vec& out) {
    if (!keys_only(v, {"x", "y", "z"})) return false;
    return real(v.get("x"), -1e6, 1e6, out.x) && real(v.get("y"), -1e6, 1e6, out.y) && real(v.get("z"), -1e6, 1e6, out.z);
}
inline bool plain(const std::string& s, size_t max, bool dots = false) {
    if (s.empty() || s.size() > max) return false;
    for (char c : s)
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || (dots && c == '.'))) return false;
    return true;
}
inline bool hexbytes(const Value& v, std::vector<uint8_t>& out, size_t max) {
    if (v.type != Value::String || v.text.size() % 2 || v.text.size() / 2 > max) return false;
    out.clear();
    for (size_t i = 0; i < v.text.size(); i += 2) {
        auto nibble = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
        const int a = nibble(v.text[i]), b = nibble(v.text[i + 1]);
        if (a < 0 || b < 0) return false;
        out.push_back(uint8_t(a << 4 | b));
    }
    return true;
}
// Any of the game's archives can lend a file, its demo archives (Demo04, Demo07..) included: the
// demo itself always plays from the port's virtual archive, so the game's checks of the running
// demo's archive name (Demo04, Demo08, Demo29, Demo37, Demo45, Demo46) never see these names.
inline bool resource(const Value& v, const char* ext, Resource& out, std::string& why) {
    if (!keys_only(v, {"archive", "file"}) && !keys_only(v, {"frame", "archive", "file", "speed", "loop", "blend"})) return fail(why, "resource needs archive and file");
    out.archive = v.get("archive").string();
    out.file = v.get("file").string();
    if (!plain(out.archive, 11)) return fail(why, "invalid archive name \"" + out.archive + "\"");
    if (!plain(out.file, 31, true) || out.file.size() < 5 || out.file.compare(out.file.size() - 4, 4, ext) != 0) return fail(why, std::string("resource file must be a ") + ext + " name");
    return true;
}
inline bool track(const Value& v, bool scalar, uint32_t frames, Track& out, std::string& why, const char* what) {
    out = {};
    if (v.type == Value::Null) return true;
    if (!keys_only(v, {"curve", "keys"})) return fail(why, std::string(what) + ": track needs curve and keys");
    const std::string curve = v.get("curve").string("linear");
    if (curve == "linear") out.curve = Curve::Linear;
    else if (curve == "smooth") out.curve = Curve::Smooth;
    else if (curve == "bspline") out.curve = Curve::BSpline;
    else if (curve == "step") out.curve = Curve::Step;
    else return fail(why, std::string(what) + ": curve must be linear, smooth, bspline or step");
    const auto& keys = v.get("keys");
    if (keys.type != Value::Array || keys.array.empty() || keys.array.size() > kMaxKeys) return fail(why, std::string(what) + ": 1..64 keys");
    for (const auto& k : keys.array) {
        Key key;
        if (!keys_only(k, {"frame", "value"}) || !integer(k.get("frame"), 0, frames, key.frame)) return fail(why, std::string(what) + ": key needs a frame inside the demo");
        if (scalar ? !real(k.get("value"), -1e6, 1e6, key.value.x) : !vec(k.get("value"), key.value)) return fail(why, std::string(what) + ": key needs a value");
        if (!out.keys.empty() && key.frame <= out.keys.back().frame) return fail(why, std::string(what) + ": key frames must increase");
        out.keys.push_back(key);
    }
    return true;
}
template <class T> inline bool frame_order(const std::vector<T>& v) { return std::is_sorted(v.begin(), v.end(), [](const T& a, const T& b) { return a.frame < b.frame; }); }
// "attach": [{"frame","actor","to","joint","offset","rotation"}], "detach": [{"frame","actor"}]
inline bool attachments(const Value& st, Demo& d, std::string& why) {
    const auto& attach = st.get("attach");
    const auto& detach = st.get("detach");
    if (attach.type == Value::Null) return detach.type == Value::Null || fail(why, "detach needs an attach");
    if (attach.type != Value::Array || attach.array.empty() || attach.array.size() > kMaxAttach) return fail(why, "demo attach must be a list of up to 8");
    if (detach.type != Value::Null && (detach.type != Value::Array || detach.array.size() > kMaxAttach)) return fail(why, "demo detach must be a list of up to 8");
    auto actor = [&](const std::string& id) -> const Actor* { for (const auto& a : d.actors) if (a.id == id) return &a; return nullptr; };
    for (const auto& v : attach.array) {
        Attach a;
        if (!keys_only(v, {"frame", "actor", "to", "joint", "offset", "rotation", "upright", "blend"}) || !integer(v.get("frame"), 0, d.frames, a.frame)) return fail(why, "attach needs a frame inside the demo");
        a.actor = v.get("actor").string(); a.to = v.get("to").string(); a.joint = v.get("joint").string();
        const Actor* carried = actor(a.actor);
        const Actor* carrier = actor(a.to);
        if (!carried || !carrier) return fail(why, "attach: actor and to must be demo actors");
        if (carried == carrier) return fail(why, "attach: an actor can't carry itself");
        if (carried->kind == Actor::Kind::Model || carrier->kind == Actor::Kind::Model) return fail(why, "attach: models from the game's archives can't carry or be carried");
        if (!plain(a.joint, 31)) return fail(why, "attach needs the carrier's joint name");
        if (v.object.contains("offset") && !vec(v.get("offset"), a.offset)) return fail(why, "attach offset must be {x,y,z}");
        if (v.object.contains("rotation") && !vec(v.get("rotation"), a.rotation)) return fail(why, "attach rotation must be {x,y,z} degrees");
        if (v.object.contains("upright")) { if (v.get("upright").type != Value::Bool) return fail(why, "attach upright must be true or false"); a.upright = v.get("upright").boolean; }
        if (v.object.contains("blend") && !integer(v.get("blend"), 0, 60, a.blend)) return fail(why, "attach blend must be 0..60 frames");
        d.attach.push_back(a);
    }
    if (!frame_order(d.attach)) return fail(why, "attach entries must be in frame order");
    for (const auto& v : detach.type == Value::Array ? detach.array : std::vector<Value>{}) {
        uint32_t frame = 0;
        if (!keys_only(v, {"frame", "actor", "fall"}) || !integer(v.get("frame"), 0, d.frames, frame)) return fail(why, "detach needs a frame inside the demo");
        if (v.object.contains("fall") && v.get("fall").type != Value::Bool) return fail(why, "detach fall must be true or false");
        const std::string id = v.get("actor").string();
        Attach* open = nullptr;  // the actor's last attach before this frame
        for (auto& a : d.attach) if (a.actor == id && a.frame < frame) open = &a;
        if (!open || open->release != kNoRelease) return fail(why, "detach of " + id + " at frame " + std::to_string(frame) + " without an attach before it");
        open->release = frame;
        open->fall = v.get("fall").boolean;
    }
    // one carrier per actor at a time; no chains (a carried actor doesn't carry); Link only in his demo clips
    for (size_t i = 0; i < d.attach.size(); ++i) {
        const auto& a = d.attach[i];
        for (size_t k = 0; k < d.attach.size(); ++k) {
            const auto& b = d.attach[k];
            if (k == i || !(a.frame < b.release && b.frame < a.release)) continue;
            if (a.actor == b.actor) return fail(why, "attach: " + a.actor + " is carried twice at once (detach it first)");
            if (a.actor == b.to) return fail(why, "attach: " + a.actor + " carries while it is carried");
        }
        if (actor(a.actor)->kind == Actor::Kind::Link) {
            const auto& modes = actor(a.actor)->modes;
            const Mode* current = nullptr;
            bool ok = true;
            for (const auto& m : modes) {
                if (m.frame <= a.frame) current = &m;
                else if (m.frame < a.release && m.mode < 512) ok = false;
            }
            if (!current || current->mode < 512 || !ok) return fail(why, "a carried Link plays one of his demo clips (mode \"clip\") while he is carried");
        }
    }
    return true;
}
// "time": [{"frame","hour"}], "weather": [{"frame","rain"}], "keep_time", "keep_weather"
inline bool light(const Value& st, Demo& d, std::string& why) {
    const auto& time = st.get("time");
    const auto& weather = st.get("weather");
    if (time.type != Value::Null) {
        if (time.type != Value::Array || time.array.empty() || time.array.size() > kMaxLightPoints) return fail(why, "demo time must be a list of up to 8");
        for (const auto& v : time.array) {
            TimeKey k;
            if (!keys_only(v, {"frame", "hour"}) || !integer(v.get("frame"), 0, d.frames, k.frame) || !real(v.get("hour"), 0, 23.99, k.hour)) return fail(why, "time needs a frame inside the demo and an hour 0..24");
            if (!d.time.empty() && k.frame <= d.time.back().frame) return fail(why, "time frames must increase");
            d.time.push_back(k);
        }
    }
    if (weather.type != Value::Null) {
        if (weather.type != Value::Array || weather.array.empty() || weather.array.size() > kMaxLightPoints) return fail(why, "demo weather must be a list of up to 8");
        for (const auto& v : weather.array) {
            WeatherKey k;
            if (!keys_only(v, {"frame", "rain"}) || !integer(v.get("frame"), 0, d.frames, k.frame) || !real(v.get("rain"), 0, 1, k.rain)) return fail(why, "weather needs a frame inside the demo and rain 0..1");
            if (!d.weather.empty() && k.frame <= d.weather.back().frame) return fail(why, "weather frames must increase");
            d.weather.push_back(k);
        }
    }
    for (const char* key : {"keep_time", "keep_weather"}) {
        if (!st.object.contains(key)) continue;
        if (st.get(key).type != Value::Bool) return fail(why, std::string(key) + " must be true or false");
        (std::string(key) == "keep_time" ? d.keep_time : d.keep_weather) = st.get(key).boolean;
    }
    if (d.keep_time && d.time.empty()) return fail(why, "keep_time needs a time change");
    if (d.keep_weather && d.weather.empty()) return fail(why, "keep_weather needs a weather change");
    if (light_points(d).size() > kMaxLightPoints) return fail(why, "a demo changes time and weather at most at 8 frames");
    return true;
}
// "fade_out": {"frame", "frames", "color"}, "fade_in": {"frames", "hold", "color"} ({} for the game's own lengths, black)
inline bool fade_color_field(const Value& f, uint32_t& out) {
    const auto& c = f.get("color");
    if (c.type != Value::Array || c.array.size() != 3) return false;
    float v[3];
    for (size_t i = 0; i < 3; ++i) {
        if (c.array[i].type != Value::Number || !std::isfinite(c.array[i].number) || c.array[i].number < 0 || c.array[i].number > 1) return false;
        v[i] = float(c.array[i].number);
    }
    out = fade_color(v[0], v[1], v[2]);
    return true;
}
inline bool fades(const Value& st, Demo& d, std::string& why) {
    const auto& out = st.get("fade_out");
    if (out.type != Value::Null) {
        FadeOut f;
        if (out.type != Value::Object || !keys_only(out, {"frame", "frames", "color"}) || !integer(out.get("frame"), 0, d.frames, f.frame)) return fail(why, "fade_out needs a frame inside the demo");
        if (out.object.contains("frames") && !integer(out.get("frames"), 1, kMaxFadeFrames, f.frames)) return fail(why, "fade_out frames must be 1..300");
        if (out.object.contains("color") && !fade_color_field(out, f.color)) return fail(why, "fade_out color is [red, green, blue], each 0..1");
        d.fade_out = f;
    }
    const auto& in = st.get("fade_in");
    if (in.type != Value::Null) {
        FadeIn f;
        if (in.type != Value::Object || !keys_only(in, {"frames", "hold", "color"})) return fail(why, "unknown fade_in field");
        if (in.object.contains("frames") && !integer(in.get("frames"), 1, kMaxFadeFrames, f.frames)) return fail(why, "fade_in frames must be 1..300");
        if (in.object.contains("hold") && !integer(in.get("hold"), 0, d.frames, f.hold)) return fail(why, "fade_in hold must be a frame inside the demo");
        if (in.object.contains("color")) { uint32_t c = 0; if (!fade_color_field(in, c)) return fail(why, "fade_in color is [red, green, blue], each 0..1"); f.color = c; }
        d.fade_in = f;
    }
    if (d.fade_in && d.fade_out && d.fade_out->frame < d.fade_in->hold) return fail(why, "fade_out must come after fade_in's hold");
    return true;
}
// "music": [{"frame", "cue", "action": "start" | "stop", "fade_frames"}]
inline bool music(const Value& st, Demo& d, std::string& why) {
    const auto& list = st.get("music");
    if (list.type == Value::Null) return true;
    if (list.type != Value::Array || list.array.size() > kMaxDemoMusic) return fail(why, "demo music must be a list of up to 16");
    for (const auto& v : list.array) {
        MusicCue m;
        if (!keys_only(v, {"frame", "cue", "action", "fade_frames"}) || !integer(v.get("frame"), 0, d.frames > 0 ? d.frames - 1 : 0, m.frame)) return fail(why, "demo music needs a frame inside the demo");
        if (!plain(v.get("cue").string(), 63, true)) return fail(why, "demo music cue must be a textual id");
        m.cue = v.get("cue").string();
        const std::string action = v.get("action").string();
        if (action != "start" && action != "stop") return fail(why, "demo music action must be start or stop");
        m.start = action == "start";
        if (v.object.contains("fade_frames") && !integer(v.get("fade_frames"), 0, kMaxMusicFade, m.fade_frames)) return fail(why, "demo music fade_frames must be 0..600");
        if (!d.music.empty() && m.frame < d.music.back().frame) return fail(why, "demo music must be in frame order");
        d.music.push_back(m);
    }
    return true;
}
// "doors": [{"frame", "actor", "params", "action": "open" | "close"}]
inline bool doors(const Value& st, Demo& d, std::string& why) {
    const auto& list = st.get("doors");
    if (list.type == Value::Null) return true;
    if (list.type != Value::Array || list.array.size() > kMaxDoors) return fail(why, "doors must be a list of up to 8");
    for (const auto& v : list.array) {
        DoorMove m;
        if (!keys_only(v, {"frame", "actor", "params", "action"}) || !integer(v.get("frame"), 0, d.frames > 0 ? d.frames - 1 : 0, m.frame)) return fail(why, "a door needs a frame inside the demo");
        m.actor = v.get("actor").string();
        if (!plain(m.actor, 7)) return fail(why, "a door needs the room's door actor (its stage name)");
        if (v.object.contains("params")) {
            const auto& p = v.get("params");
            uint32_t value = 0;
            if (p.type == Value::String && p.text.size() > 2 && p.text.size() <= 10 && p.text.compare(0, 2, "0x") == 0 && p.text.find_first_not_of("0123456789abcdefABCDEF", 2) == std::string::npos)
                value = uint32_t(std::stoul(p.text.substr(2), nullptr, 16));
            else if (!integer(p, 0, 4294967295.0, value)) return fail(why, "door params must be a number or \"0x\" hex");
            m.params = value;
        }
        const std::string action = v.get("action").string();
        if (action != "open" && action != "close") return fail(why, "a door's action is open or close");
        m.open = action == "open";
        if (!d.doors.empty() && m.frame < d.doors.back().frame) return fail(why, "doors must be in frame order");
        d.doors.push_back(m);
    }
    return true;
}
// "shakes": [{"frame", "frames" (a quake; without it a jolt), "strength" 1..8, "rumble"}]
inline bool shakes(const Value& st, Demo& d, std::string& why) {
    const auto& list = st.get("shakes");
    if (list.type == Value::Null) return true;
    if (list.type != Value::Array || list.array.size() > kMaxShakes) return fail(why, "shakes must be a list of up to 16");
    uint32_t quake_end = 0;
    for (const auto& v : list.array) {
        Shake s;
        if (!keys_only(v, {"frame", "frames", "strength", "rumble"}) || !integer(v.get("frame"), 0, d.frames > 0 ? d.frames - 1 : 0, s.frame)) return fail(why, "a shake needs a frame inside the demo");
        if (v.object.contains("frames") && (!integer(v.get("frames"), 1, kMaxFrames, s.frames) || s.frame + s.frames > d.frames)) return fail(why, "a shake's frames must end inside the demo");
        if (v.object.contains("strength") && !integer(v.get("strength"), 1, kMaxShakeStrength, s.strength)) return fail(why, "shake strength must be 1..8");
        if (v.object.contains("rumble")) { if (v.get("rumble").type != Value::Bool) return fail(why, "shake rumble must be true or false"); s.rumble = v.get("rumble").boolean; }
        if (!d.shakes.empty() && s.frame < d.shakes.back().frame) return fail(why, "shakes must be in frame order");
        if (s.frames && s.frame < quake_end) return fail(why, "quakes may not overlap");
        if (s.frames) quake_end = s.frame + s.frames;
        d.shakes.push_back(s);
    }
    return true;
}
}  // namespace parse_detail

inline bool parse(const mods::json::Value& st, Demo& d, std::string& why) {
    using namespace parse_detail;
    using mods::json::Value;
    d = {};
    if (!keys_only(st, {"type", "frames", "origin", "angle", "camera", "actors", "sounds", "particles", "messages", "attach", "detach", "time", "weather", "keep_time", "keep_weather", "fade_out", "fade_in", "music", "shakes", "doors", "searchlights"}) || st.get("type").string() != "demo")
        return fail(why, "unknown demo field");
    if (!integer(st.get("frames"), 1, kMaxFrames, d.frames)) return fail(why, "demo needs frames 1..9000");
    if (st.object.contains("searchlights")) {  // the mods' data searchlights stay lit through it (else dark for a demo)
        if (st.get("searchlights").type != Value::Bool) return fail(why, "demo searchlights must be true or false");
        d.searchlights = st.get("searchlights").boolean;
    }
    const auto& origin = st.get("origin");
    if (origin.type == Value::String) {
        if (origin.text != "link") return fail(why, "demo origin must be \"link\" or a position");
        d.origin_link = true;
    } else if (origin.type != Value::Null) {
        Vec o;
        if (!vec(origin, o)) return fail(why, "invalid demo origin");
        d.origin = o;
    }
    if (st.object.contains("angle") && !real(st.get("angle"), -360, 360, d.angle)) return fail(why, "demo angle must be -360..360");
    const auto& cam = st.get("camera");
    if (cam.type != Value::Null) {
        if (!keys_only(cam, {"eye", "target", "fovy", "roll"})) return fail(why, "unknown demo camera field");
        if (!track(cam.get("eye"), false, d.frames, d.eye, why, "camera eye") || !track(cam.get("target"), false, d.frames, d.target, why, "camera target") ||
            !track(cam.get("fovy"), true, d.frames, d.fovy, why, "camera fovy") || !track(cam.get("roll"), true, d.frames, d.roll, why, "camera roll"))
            return false;
        if (d.eye.keys.empty() != d.target.keys.empty()) return fail(why, "demo camera needs eye and target together");
        for (const auto& k : d.fovy.keys) if (k.value.x < 5 || k.value.x > 120) return fail(why, "camera fovy must be 5..120");
    }
    const auto& actors = st.get("actors");
    if (actors.type != Value::Null) {
        if (actors.type != Value::Array || actors.array.size() > kMaxActors) return fail(why, "demo actors must be a list of up to 24");
        std::set<std::string> ids, names;
        for (const auto& a : actors.array) {
            Actor x;
            if (!keys_only(a, {"id", "actor", "model", "character", "spawn", "params", "position", "rotation", "scale", "clips", "modes", "data", "hidden", "show", "look_at", "position_relative", "ground", "btp", "moves_through_hold", "resident", "faces"})) return fail(why, "unknown demo actor field");
            x.id = a.get("id").string();
            if (!plain(x.id, 31) || !ids.insert(x.id).second) return fail(why, "demo actor needs a unique id");
            if (int(a.object.contains("actor")) + int(a.object.contains("model")) + int(a.object.contains("character")) + int(a.object.contains("resident")) != 1)
                return fail(why, "demo actor " + x.id + ": one of actor, model, character or resident");
            if (a.object.contains("resident")) {
                // the stage's own game character (Ho Ho, a Rito, a villager), taken over as it stands: the demo binds the
                // room's actor by its name, as the game's demos bind theirs, and drives it (story_demo apply_residents)
                x.kind = Actor::Kind::Game;
                x.resident = true;
                x.spawn = false;
                x.actor = a.get("resident").string();
                if (!plain(x.actor, 7) || x.actor == "Link" || x.actor.rfind("d_act", 0) == 0) return fail(why, "demo actor " + x.id + ": resident is the stage name of a game character in the room (\"Ah\" for Ho Ho)");
                if (!names.insert(x.actor).second) return fail(why, "demo actor " + x.actor + " listed twice");
                if (a.object.contains("spawn") || a.object.contains("params") || a.object.contains("hidden") || a.object.contains("show"))
                    return fail(why, "demo actor " + x.id + ": a resident is the room's own character, as it stands (no spawn, params, hidden or show)");
            } else if (a.object.contains("character")) {
                x.kind = Actor::Kind::Character;
                x.character = a.get("character").string();
                if (!plain(x.character, 63)) return fail(why, "demo actor " + x.id + ": invalid character id");
            } else if (a.object.contains("model")) {
                x.kind = Actor::Kind::Model;
                if (!resource(a.get("model"), ".bdl", x.model, why)) return fail(why, "demo actor " + x.id + ": " + why);
                // its eyes (a texture pattern animation of the archive: Ho Ho's blink "maba.btp")
                if (a.object.contains("btp") && !resource(a.get("btp"), ".btp", x.btp, why)) return fail(why, "demo actor " + x.id + ": btp: " + why);
            } else {
                x.actor = a.get("actor").string();
                if (!plain(x.actor, 7) || x.actor.rfind("d_act", 0) == 0) return fail(why, "demo actor " + x.id + ": invalid stage actor name");
                if (!names.insert(x.actor).second) return fail(why, "demo actor " + x.actor + " listed twice");
                x.kind = x.actor == "Link" ? Actor::Kind::Link : Actor::Kind::Game;
            }
            if (a.object.contains("spawn") || a.object.contains("params")) {
                if (x.kind != Actor::Kind::Game) return fail(why, "demo actor " + x.id + ": spawn and params are for game actors");
                if (a.object.contains("spawn")) {
                    const auto& v = a.get("spawn");
                    if (v.type == Value::String && v.text == "always") x.own = true;
                    else if (v.type != Value::Bool) return fail(why, "spawn must be true, false or \"always\"");
                    else x.spawn = v.boolean;
                }
                if (a.object.contains("params")) {
                    const auto& v = a.get("params");
                    if (v.type == Value::String && v.text.size() > 2 && v.text.size() <= 10 && v.text.compare(0, 2, "0x") == 0 && v.text.find_first_not_of("0123456789abcdefABCDEF", 2) == std::string::npos)
                        x.params = uint32_t(std::stoul(v.text.substr(2), nullptr, 16));
                    else if (!integer(v, 0, 4294967295.0, x.params)) return fail(why, "params must be a number or \"0x\" hex");
                }
            }
            if (!track(a.get("position"), false, d.frames, x.position, why, "actor position") || !track(a.get("rotation"), false, d.frames, x.rotation, why, "actor rotation") ||
                !track(a.get("scale"), false, d.frames, x.scale, why, "actor scale"))
                return fail(why, "demo actor " + x.id + ": " + why);
            if (a.object.contains("btp") && x.kind != Actor::Kind::Model) return fail(why, "demo actor " + x.id + ": btp is for a model of the game's archives");
            if (a.object.contains("moves_through_hold")) {
                if (a.get("moves_through_hold").type != Value::Bool) return fail(why, "demo actor " + x.id + ": moves_through_hold is true or false");
                x.moves_through_hold = a.get("moves_through_hold").boolean;
                // what goes on through a hold is a curve: a track of two keys or more that isn't stepped
                auto moving = [](const Track& t) { return t.keys.size() >= 2 && t.curve != Curve::Step; };
                if (x.moves_through_hold && !moving(x.position) && !moving(x.rotation) && !moving(x.scale))
                    return fail(why, "demo actor " + x.id + ": moves_through_hold needs a position, rotation or scale track of two keys or more (not step)");
            }
            const auto& clips = a.get("clips");
            if (clips.type != Value::Null) {
                if (x.kind == Actor::Kind::Link) return fail(why, "Link plays demo modes, not clips");
                if (clips.type != Value::Array || clips.array.size() > kMaxEvents) return fail(why, "demo actor " + x.id + ": clips must be a list");
                if (x.kind == Actor::Kind::Character) {
                    for (const auto& c : clips.array) {
                        NamedClip clip;
                        if (!keys_only(c, {"frame", "clip", "loop", "blend"}) || !integer(c.get("frame"), 0, d.frames, clip.frame) || !plain(c.get("clip").string(), 31)) return fail(why, "demo actor " + x.id + ": a character clip needs frame and its clip name");
                        clip.clip = c.get("clip").string();
                        if (c.object.contains("loop")) { if (c.get("loop").type != Value::Bool) return fail(why, "clip loop must be true or false"); clip.loop = c.get("loop").boolean; }
                        if (c.object.contains("blend")) { uint32_t b = 0; if (!integer(c.get("blend"), 0, 60, b)) return fail(why, "clip blend must be 0..60 frames"); clip.blend = int32_t(b); }
                        x.named_clips.push_back(clip);
                    }
                    if (!frame_order(x.named_clips)) return fail(why, "demo clips must be in frame order");
                }
                for (const auto& c : x.kind == Actor::Kind::Character ? std::vector<Value>{} : clips.array) {
                    Clip clip;
                    if (!keys_only(c, {"frame", "archive", "file", "speed", "loop", "blend"}) || !integer(c.get("frame"), 0, d.frames, clip.frame)) return fail(why, "demo actor " + x.id + ": clip needs a frame");
                    if (!resource(c, ".bck", clip.resource, why)) return fail(why, "demo actor " + x.id + ": " + why);
                    if (c.object.contains("speed") && !real(c.get("speed"), 0, 8, clip.speed)) return fail(why, "clip speed must be 0..8");
                    if (c.object.contains("loop")) { if (c.get("loop").type != Value::Bool) return fail(why, "clip loop must be true or false"); clip.loop = c.get("loop").boolean; }
                    if (c.object.contains("blend")) { uint32_t b = 0; if (!integer(c.get("blend"), 0, 60, b)) return fail(why, "clip blend must be 0..60 frames"); clip.blend = int32_t(b); }
                    x.clips.push_back(clip);
                }
                if (!frame_order(x.clips)) return fail(why, "demo clips must be in frame order");
            }
            const auto& modes = a.get("modes");
            if (modes.type != Value::Null) {
                if (x.kind != Actor::Kind::Link) return fail(why, "only Link has demo modes");
                if (modes.type != Value::Array || modes.array.size() > kMaxEvents) return fail(why, "Link modes must be a list");
                for (const auto& m : modes.array) {
                    Mode mode;
                    if (!keys_only(m, {"frame", "mode", "data", "clip", "btp", "btk", "loop", "blend"}) || !integer(m.get("frame"), 0, d.frames, mode.frame)) return fail(why, "Link mode needs a frame");
                    if (m.get("mode").type == Value::String) { mode.mode = link_mode(m.get("mode").text); if (!mode.mode) return fail(why, "unknown Link mode \"" + m.get("mode").text + "\""); }
                    else if (m.object.contains("mode")) { if (!integer(m.get("mode"), 1, 0xFFFF, mode.mode)) return fail(why, "Link mode must be a name or 1..65535"); }
                    else if (m.object.contains("clip")) mode.mode = 512;
                    else return fail(why, "Link mode needs mode or clip");
                    if (m.object.contains("data") && !hexbytes(m.get("data"), mode.data, 64)) return fail(why, "Link mode data must be hex bytes");
                    if (m.object.contains("clip")) {
                        mode.clip = m.get("clip").string();
                        if (mode.mode != 512 || !mode.data.empty() || !plain(mode.clip, 31, true) || mode.clip.size() < 5 || mode.clip.compare(mode.clip.size() - 4, 4, ".bck") != 0)
                            return fail(why, "a Link clip is a .bck of his demo animations, with mode \"clip\" and no data");
                    }
                    // a clip's face (btp + btk), loop and blend
                    const bool face = m.object.contains("btp") || m.object.contains("btk");
                    if ((face || m.object.contains("loop") || m.object.contains("blend")) && mode.clip.empty()) return fail(why, "btp, btk, loop and blend go with a Link clip");
                    if (face) {
                        mode.btp = m.get("btp").string(); mode.btk = m.get("btk").string();
                        auto named = [](const std::string& f, const char* ext) { return plain(f, 31, true) && f.size() >= 5 && f.compare(f.size() - 4, 4, ext) == 0; };
                        if (!named(mode.btp, ".btp") || !named(mode.btk, ".btk")) return fail(why, "a Link clip's face needs both btp (a .btp) and btk (a .btk) of his demo animations");
                    }
                    if (m.object.contains("loop")) { if (m.get("loop").type != Value::Bool) return fail(why, "Link clip loop must be true or false"); mode.loop = m.get("loop").boolean; }
                    if (m.object.contains("blend")) { uint32_t b = 0; if (!integer(m.get("blend"), 0, 60, b)) return fail(why, "Link clip blend must be 0..60 frames"); mode.blend = int32_t(b); }
                    x.modes.push_back(mode);
                }
                if (!frame_order(x.modes)) return fail(why, "Link modes must be in frame order");
            }
            if (a.object.contains("look_at") || a.object.contains("position_relative")) {
                if (x.kind != Actor::Kind::Link) return fail(why, "demo actor " + x.id + ": look_at and position_relative are Link's");
                if (a.object.contains("position_relative")) {
                    if (a.get("position_relative").type != Value::Bool) return fail(why, "Link's position_relative must be true or false");
                    x.position_relative = a.get("position_relative").boolean;
                    if (x.position_relative && x.position.keys.empty()) return fail(why, "Link's position_relative needs his position keys");
                }
                const auto& look = a.get("look_at");
                if (look.type == Value::String) x.look_at.push_back({0, look.text});  // from the start
                else if (look.type == Value::Array && !look.array.empty() && look.array.size() <= kMaxEvents) {
                    for (const auto& l : look.array) {
                        LookAt at;
                        if (!keys_only(l, {"frame", "actor", "position"}) || !integer(l.get("frame"), 0, d.frames, at.frame) ||
                            (l.get("actor").type != Value::String && l.get("actor").type != Value::Null) ||
                            (l.get("actor").type == Value::String && l.object.contains("position")))
                            return fail(why, "Link's look_at is an actor id, or a list of {frame, actor} or {frame, position} (actor null: he looks where he will)");
                        at.actor = l.get("actor").type == Value::String ? l.get("actor").text : "";
                        if (l.object.contains("position")) {  // a place in the world (relative to the demo's origin, as its keys)
                            Vec p;
                            if (!vec(l.get("position"), p)) return fail(why, "Link's look_at position is {x, y, z}");
                            at.position = p;
                        }
                        x.look_at.push_back(at);
                    }
                    if (!frame_order(x.look_at)) return fail(why, "Link's look_at must be in frame order");
                } else if (look.type != Value::Null)
                    return fail(why, "Link's look_at is an actor id, or a list of {frame, actor} (actor null: he looks where he will)");
            }
            const auto& faces = a.get("faces");
            if (faces.type != Value::Null) {
                // his face while his clip runs on: {frame, btp, btk} (his demo animations'), {frame, face: daPyFace index}
                // (his own player faces) or {frame, face: "own"} (back to his own face)
                if (x.kind != Actor::Kind::Link) return fail(why, "demo actor " + x.id + ": faces are Link's");
                if (faces.type != Value::Array || faces.array.size() > kMaxEvents) return fail(why, "Link's faces must be a list");
                for (const auto& f : faces.array) {
                    Face face;
                    if (!keys_only(f, {"frame", "btp", "btk", "face"}) || !integer(f.get("frame"), 0, d.frames, face.frame)) return fail(why, "Link's face needs a frame");
                    const bool files = f.object.contains("btp") || f.object.contains("btk");
                    if (files == f.object.contains("face")) return fail(why, "Link's face is btp and btk (his cutscene face) or face (one of his own, or \"own\")");
                    if (files) {
                        face.btp = f.get("btp").string(), face.btk = f.get("btk").string();
                        auto named = [](const std::string& n, const char* ext) { return plain(n, 31, true) && n.size() >= 5 && n.compare(n.size() - 4, 4, ext) == 0; };
                        if (!named(face.btp, ".btp") || !named(face.btk, ".btk")) return fail(why, "Link's face needs both btp (a .btp) and btk (a .btk) of his demo animations");
                    } else if (f.get("face").type == Value::String && f.get("face").text == "own") face.own = true;
                    else {
                        uint32_t n = 0;
                        if (!integer(f.get("face"), 0, kLinkFaces - 1, n)) return fail(why, "Link's face is one of his own faces by number (0..172, daPyFace) or \"own\"");
                        face.face = int32_t(n);
                    }
                    x.faces.push_back(face);
                }
                if (!frame_order(x.faces)) return fail(why, "Link's faces must be in frame order");
                // his face changes while a clip of his plays: the clip (a mode with one) in force at each face's frame
                for (const auto& face : x.faces) {
                    const Mode* in = nullptr;
                    for (const auto& m : x.modes) if (m.frame <= face.frame) in = &m;
                    if (!in || in->clip.empty()) return fail(why, "Link's face at frame " + std::to_string(face.frame) + " needs a clip of his playing then (a mode with a clip at or before it)");
                    if (in->frame == face.frame) return fail(why, "Link's face at frame " + std::to_string(face.frame) + " is on his clip's own frame: give the clip its btp and btk, or the face a later frame");
                }
            }
            const auto& data = a.get("data");
            if (data.type != Value::Null) {
                if (data.type != Value::Array || data.array.size() > kMaxEvents) return fail(why, "demo actor data must be a list");
                for (const auto& e : data.array) {
                    Data item;
                    if (!keys_only(e, {"frame", "id", "bytes"}) || !integer(e.get("frame"), 0, d.frames, item.frame) || !integer(e.get("id"), 0, 255, item.id) || !hexbytes(e.get("bytes"), item.bytes, 64))
                        return fail(why, "demo actor data needs frame, id and hex bytes");
                    x.data.push_back(item);
                }
            }
            if (a.object.contains("ground")) {
                if (x.kind != Actor::Kind::Character || a.get("ground").type != Value::Bool) return fail(why, "demo actor " + x.id + ": ground (true or false) is for a character (one of the mod's placed actors)");
                x.ground = a.get("ground").boolean;
            }
            if (a.object.contains("hidden") || a.object.contains("show")) {
                if (x.kind != Actor::Kind::Game || x.spawn != !a.object.contains("spawn") || x.own || a.object.contains("params")) return fail(why, "demo actor " + x.id + ": hidden and show are for the room's own actors (no params; \"spawn\" may only be false)");
                if (a.object.contains("hidden") && a.object.contains("show")) return fail(why, "demo actor " + x.id + ": hidden or show, not both");
                if (a.object.contains("hidden") && a.get("hidden").type != Value::Bool) return fail(why, "demo actor " + x.id + ": hidden must be true or false");
                x.hidden = a.get("hidden").boolean;
                if (!track(a.get("show"), true, d.frames, x.show, why, "actor show")) return fail(why, "demo actor " + x.id + ": " + why);
                for (const auto& k : x.show.keys)
                    if (k.value.x != 0 && k.value.x != 1) return fail(why, "demo actor " + x.id + ": show keys are 0 (not drawn) or 1");
                x.spawn = false;  // the room's own
            }
            d.actors.push_back(std::move(x));
        }
    }
    auto find_actor = [&](const std::string& id) { return std::any_of(d.actors.begin(), d.actors.end(), [&](const Actor& a) { return a.id == id; }); };
    for (const auto& a : d.actors)  // Link looks at another of the demo's actors
        for (const auto& l : a.look_at)
            if (!l.actor.empty()) {
                const auto it = std::find_if(d.actors.begin(), d.actors.end(), [&](const Actor& o) { return o.id == l.actor; });
                if (it == d.actors.end()) return fail(why, "Link's look_at: unknown demo actor " + l.actor);
                if (it->kind == Actor::Kind::Link) return fail(why, "Link's look_at names another demo actor, not Link");
            }
    const auto& sounds = st.get("sounds");
    if (sounds.type != Value::Null) {
        if (sounds.type != Value::Array || sounds.array.size() > kMaxEvents) return fail(why, "demo sounds must be a list");
        for (const auto& s : sounds.array) {
            Sound x;
            if (!keys_only(s, {"frame", "id", "actor", "position", "volume", "pan"}) || !integer(s.get("frame"), 0, d.frames, x.frame) || !integer(s.get("id"), 1, 0xFFFFFFFE, x.id))
                return fail(why, "demo sound needs frame and id");
            if (s.object.contains("actor") && s.object.contains("position")) return fail(why, "demo sound: actor or position");
            if (s.object.contains("actor")) { x.actor = s.get("actor").string(); if (!find_actor(x.actor)) return fail(why, "demo sound: unknown actor " + x.actor); }
            if (s.object.contains("position")) { Vec p; if (!vec(s.get("position"), p)) return fail(why, "demo sound: invalid position"); x.position = p; }
            if (s.object.contains("volume") && !real(s.get("volume"), 0, 1, x.volume)) return fail(why, "demo sound volume must be 0..1");
            if (s.object.contains("pan") && !real(s.get("pan"), 0, 1, x.pan)) return fail(why, "demo sound pan must be 0..1");
            d.sounds.push_back(x);
        }
    }
    const auto& particles = st.get("particles");
    if (particles.type != Value::Null) {
        if (particles.type != Value::Array || particles.array.size() > kMaxEvents) return fail(why, "demo particles must be a list");
        for (const auto& p : particles.array) {
            Particle x;
            if (!keys_only(p, {"frame", "id", "actor", "joint", "position", "frames", "life", "rate", "fade_out"}) || !integer(p.get("frame"), 0, d.frames, x.frame) ||
                !integer(p.get("id"), 0, 0xFFFF, x.id))
                return fail(why, "demo particle needs frame and id");
            // its emitter the game's way (demo_scene.h Particle): how long it emits, each particle's life, its rate
            if (p.object.contains("frames") && !integer(p.get("frames"), 1, kMaxParticleFrames, x.frames)) return fail(why, "demo particle frames (how long it emits) is 1..600");
            if (p.object.contains("life") && !integer(p.get("life"), 1, kMaxParticleLife, x.life)) return fail(why, "demo particle life (each particle's, in frames) is 1..600");
            if (p.object.contains("rate")) {
                const auto& r = p.get("rate");
                if (r.type != Value::Number || !(r.number > 0 && r.number <= kMaxParticleRate)) return fail(why, "demo particle rate (particles a frame) is more than 0, up to 100");
                x.rate = float(r.number);
            }
            if (p.object.contains("fade_out")) {
                const auto& f = p.get("fade_out");
                ParticleFade pf;
                if (f.type != Value::Object || !keys_only(f, {"frame", "frames"}) || !integer(f.get("frame"), x.frame + 1, d.frames, pf.frame) ||
                    !integer(f.get("frames"), 1, kMaxParticleFade, pf.frames))
                    return fail(why, "demo particle fade_out is {frame (after the particle's, inside the demo), frames 1..300}");
                x.fade_out = pf;
            }
            if (p.object.contains("actor") == p.object.contains("position")) return fail(why, "demo particle: actor or position, exclusively");
            if (p.object.contains("actor")) {
                x.actor = p.get("actor").string();
                if (!find_actor(x.actor)) return fail(why, "demo particle: unknown actor " + x.actor);
                if (p.object.contains("joint")) { x.joint = p.get("joint").string(); if (!plain(x.joint, 31)) return fail(why, "demo particle: invalid joint name"); }
            } else {
                if (p.object.contains("joint")) return fail(why, "demo particle: a joint needs an actor");
                Vec v;
                if (!vec(p.get("position"), v)) return fail(why, "demo particle: invalid position");
                x.position = v;
            }
            d.particles.push_back(x);
        }
    }
    const auto& messages = st.get("messages");
    if (messages.type != Value::Null) {
        if (messages.type != Value::Array || messages.array.size() > 16) return fail(why, "demo messages must be a list of up to 16");
        for (const auto& m : messages.array) {
            Message x;
            if (!keys_only(m, {"frame", "text", "voice", "speaker"}) || !integer(m.get("frame"), 0, d.frames >= 2 ? d.frames - 2 : 0, x.frame) || d.frames < 2 || m.get("text").type != Value::String || m.get("text").text.empty() || m.get("text").text.size() > 400)
                return fail(why, "demo message needs a frame before the end and text");
            x.text = m.get("text").text;
            if (m.object.contains("speaker")) {  // one of the demo's actors (checked by the world editor's demo_lanes)
                x.speaker = m.get("speaker").string();
                if (std::none_of(d.actors.begin(), d.actors.end(), [&](const Actor& a) { return a.id == x.speaker; }))
                    return fail(why, "demo message: unknown speaker " + x.speaker + " (one of the demo's actors)");
            }
            if (m.object.contains("voice") && !text_voice::parse(m.get("voice"), x.voice, why)) return fail(why, "demo message: " + why);
            {
                std::u16string checked;
                std::string w;
                if (!text_size::append(x.text, true, checked, w)) return fail(why, "demo message: " + w);
            }
            if (!d.messages.empty() && x.frame <= d.messages.back().frame) return fail(why, "demo message frames must increase");
            d.messages.push_back(x);
        }
    }
    if (!parse_detail::attachments(st, d, why) || !parse_detail::light(st, d, why) || !parse_detail::fades(st, d, why) || !parse_detail::music(st, d, why) || !parse_detail::shakes(st, d, why) || !parse_detail::doors(st, d, why)) return false;
    if (d.actors.empty() && d.eye.keys.empty()) return fail(why, "demo needs a camera or actors");
    return true;
}

}  // namespace demo_scene
