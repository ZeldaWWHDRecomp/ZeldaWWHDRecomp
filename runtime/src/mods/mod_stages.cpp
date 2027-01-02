// SPDX-License-Identifier: MPL-2.0
// Mod stages in the running game: see mod_stages.h.
#include "mod_stages.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <thread>
#include <deque>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>

#include "../editor/stage_files.h"
#include "../platform/process.h"
#include "../runtime.h"
#include "../savestate.h"
#include "guest_addr.h"
#include "runtime.h"
#include "story_store.h"
#include "mod_hash.h"
#include "../platform/host.h"
#include "guest_build.h"
#include "guest_hud.h"
#include "guest_png.h"
#include "mod_stages_pictures.h"
#include "mod_stages_check.h"
#include "mod_stages_lights.h"
#include "picture_packer.h"
#include "../input.h"
#include "story_world_placement.h"
#include "mod_stages_map_floors.h"
#include "mod_stages_map_style.h"
#include "game_layouts.h"
#include "game_look.h"
#include "story_notebook_page.h"
#include "overlay/extensions.h"
#if WWHD_DECOMP
#include "../t60/t60.h"
#endif

extern "C" void f_020277AC_orig(Cpu* c);
extern "C" void f_025217F8_orig(Cpu* c);
extern "C" void f_02522198_orig(Cpu* c);
extern "C" void f_0273AA24_orig(Cpu* c);
extern "C" void f_025B9C9C_orig(Cpu* c);
extern "C" void f_025B9D24_orig(Cpu* c);
extern "C" void f_025B9174_orig(Cpu* c);
extern "C" void f_02175C34_orig(Cpu* c);
extern "C" void f_02079D08_orig(Cpu* c);
extern "C" void f_0237A468_orig(Cpu* c);
extern "C" void f_0237A6D4_orig(Cpu* c);
extern "C" void f_02377764_orig(Cpu* c);
extern "C" void f_02376B14_orig(Cpu* c);
extern "C" void f_02418E00_orig(Cpu* c);
extern "C" void f_0239705C_orig(Cpu* c);

namespace mod_stages {
void draw_map(Cpu* c);
namespace {
namespace fs = std::filesystem;

struct Built {
    Info info;
    Stage stage;
    std::string dir;                          // the stage cache folder
    std::map<std::string, std::string> files;  // "<name>_Stage.szs", "<name>_Room<n>.szs" -> path
    uint16_t key = 0;                          // the mod save area key (save_key)
    uint16_t group_key = 0;                    // its save group's key (save_key of the group)
    unsigned group_index = 0;                  // the save group's number this session (its dungeon switches)
    std::map<std::string, std::string> names;  // the package's stage ids -> game names (its warps)
    // the dungeon map: each room's picture (the builder's, seen from above) and where it lies
    struct MapRoom {
        uint32_t revision = 0;
        unsigned room = 0;
        int floor = 1;
        double x = 0, z = 0, units = 1;
        uint32_t width = 0, height = 0;
        std::shared_ptr<std::vector<uint8_t>> rgba;
        uint32_t image = 0;            // its picture in the game's style while the map is shown (0: none yet)
        uint32_t image_unvisited = 0;  // the faint one, for a room only the dungeon map shows
        double pad = 0;                // the pictures' rim outside the room (world units each side)
        std::shared_ptr<std::vector<uint8_t>> custom;  // the room's "map_image" (the package's own picture), RGBA
        uint32_t custom_width = 0, custom_height = 0;
    };
    std::vector<MapRoom> map_rooms;
    std::vector<std::string> notes;  // the builder's remarks
    bool background = false;         // built after start-up (background builds, below): replaces its waiting entry
    std::string music_like;
    int music_id = -1;                         // spotNameToId's answer for the stage (-1: not looked up yet)
    // live rooms (mod_stages_live.cpp): the package folder it is built from, its files' SHA-256 (the builder's), and for
    // an editor's rebuild what changed against the stage it replaces
    std::string package_dir;
    std::map<std::string, std::string> digests;
    bool stage_changed = false;           // its Stage archive differs (a room swap can't bring that: a warp does)
    std::vector<unsigned> rooms_changed;  // the rooms whose archives differ
    bool swap_rooms = false;              // apply_pending swaps the changed rooms in where Link is (live rooms)
};
std::mutex g_mutex;
// The built stages. Changed only before the game runs (start-up) and then only on the game thread
// (apply_pending: the editor's rebuilds), always under g_mutex; the game thread's own readers (hooks, logic) read
// without it. A deque: an element keeps its address when stages are added, and a rebuilt stage replaces its
// element in place.
std::deque<Built> g_stages;
std::vector<Built> g_pending;  // rebuilt stages waiting for the game thread (under g_mutex)
std::string g_game_dir;
std::map<std::string, Value> g_manifests;  // each package's manifest (its stages' "then" actions name its quests)
std::function<bool(const std::string&, const std::vector<story_notebook::StoryAction>&)> g_story_actions;
unsigned g_record_generation = 0;  // counts the stage records the game took (getSave): a new record isn't a change
// the stages' enemies with their own health or speed (enemy_overrides.h), for story_enemies to find by place
void note_enemy_overrides() {
    auto& list = enemy_overrides::stage_enemies();
    list.clear();
    for (const auto& b : g_stages)
        for (const auto& r : b.stage.rooms)
            for (const auto& a : r.actors)
                if (a.overrides.any())
                    list.push_back({b.info.name, r.room, {float(a.position.x), float(a.position.y), float(a.position.z)}, a.actor, a.overrides});
}
// a "then" of the package's stage (JSON, checked when the manifest was read): its story actions run
void run_then(const std::string& mod, const std::string& then, const std::string& what) {
    if (then.empty()) return;
    std::vector<story_notebook::StoryAction> list;
    std::string why;
    const auto it = g_manifests.find(mod);
    if (it == g_manifests.end() || !story_notebook::world_manifest::actions(it->second, mods::json::parse(then), list, why)) {
        LOG("[mod-stages] %s: %s: its actions can't run (%s)", mod.c_str(), what.c_str(), why.c_str());
        return;
    }
    const bool ok = g_story_actions && g_story_actions(mod, list);
    LOG("[mod-stages] %s: %s: %zu story action(s)%s", mod.c_str(), what.c_str(), list.size(), ok ? "" : " (not all ran)");
}

// the game's play state (savestate.cpp kPlay): the start stage (name[8], point s16, room s8, layer s8) and the
// next stage (the same and enabled u8, wipe u8)
uint32_t play() { return GD(0x1046F0B0); }
uint32_t start_stage() { return play() + 0x5134; }
uint32_t next_stage() { return play() + 0x5140; }
const uint32_t kSavePtr = GD(0x101F84DC);  // the save area; dSv_player_return_place_c at +0x50 (name[8], room s8, point u8)
constexpr uint32_t kReturnPlace = 0x50;
// JAIZelBasic::spotNameToId's table (120 stage names; a stage's spot id is its index + 1) and the spot ids whose
// scene reads a dungeon's save bits (the boss rooms: mod_stages_manifest.h music_allowed)
const uint32_t kSpotNames = GD(0x1018E6D4);
constexpr uint32_t kSpots = 120;
constexpr uint32_t kStoryScenes[] = {0x02, 0x07, 0x18, 0x25, 0x2D};

std::string guest_text(uint32_t ea, size_t max) {
    if (ea < mem::kMem2Start || ea >= mem::kMem2End) return {};
    std::string s;
    for (size_t i = 0; i < max; i++) {
        const char ch = char(ld8(ea + uint32_t(i)));
        if (!ch) break;
        s.push_back(ch);
    }
    return s;
}
std::string current_stage() { return guest_text(start_stage(), 8); }

const Built* by_name(const std::string& name) {
    for (const auto& b : g_stages)
        if (b.info.name == name) return &b;
    return nullptr;
}

// the game's stages (room archives in Stage/ and the packs) and its Stage archive names, read once
const std::set<std::string>& game_stages(const std::string& dir) {
    static std::set<std::string> names;
    static bool read = false;
    if (!read) {
        read = true;
        for (const auto& [stage, rooms] : editor::game_stage_rooms(dir)) names.insert(stage);
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(fs::path(dir) / "content" / "Common" / "Stage", ec)) {
            const std::string f = e.path().filename().string();
            const size_t at = f.find('_');
            if (at != std::string::npos && at > 0) names.insert(f.substr(0, at));
        }
    }
    return names;
}
bool game_room(const std::string& stage, unsigned room) {
    for (const auto& [s, rooms] : editor::game_stage_rooms(g_game_dir))
        if (s == stage) return std::find(rooms.begin(), rooms.end(), int(room)) != rooms.end();
    return false;
}

std::string read_file(const fs::path& p, size_t limit) {
    std::ifstream f(p, std::ios::binary);
    std::string s(limit + 1, '\0');
    f.read(s.data(), std::streamsize(s.size()));
    s.resize(size_t(f.gcount()));
    return s.size() > limit ? std::string() : s;
}
bool write_file(const fs::path& p, const std::string& body) {
    const fs::path temp = p.string() + ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out.write(body.data(), std::streamsize(body.size()));
        if (!out) return false;
    }
    std::error_code ec;
    fs::rename(temp, p, ec);
    return !ec;
}

// one stage's checks against the player's game files and its recipe in its stage cache folder `dir`; false with a reason
bool prepare(const Stage& s, const std::string& name, const std::map<std::string, std::string>& names, const std::string& package_dir,
             const std::string& data_dir, const std::vector<std::string>& python, const std::string& tool, std::string& why, fs::path& dir) {
    // what the player's game files must have: the template's archives, every kit room, the entrance and the
    // game rooms the exits and entries name (a missing archive stops the game)
    if (!game_stages(g_game_dir).count(s.template_stage)) return why = "the game has no stage " + s.template_stage, false;
    for (const auto& r : s.rooms)
        if (!game_room(r.kit_stage.empty() ? s.template_stage : r.kit_stage, r.kit))
            return why = "the kit room " + (r.kit_stage.empty() ? s.template_stage : r.kit_stage) + " room " + std::to_string(r.kit) + " is not in the game", false;
    if (!game_room(s.entrance.stage, s.entrance.room))
        return why = "the entrance " + s.entrance.stage + " room " + std::to_string(s.entrance.room) + " is not in the game", false;
    for (const auto& r : s.rooms)
        for (const auto& e : r.exits)
            if (!e.to.own && !game_room(e.to.stage, e.to.room))
                return why = "exit " + e.id + " leads to " + e.to.stage + " room " + std::to_string(e.to.room) + ", which is not in the game", false;
    for (const auto& w : s.warps)
        if (!w.to.own && !game_room(w.to.stage, w.to.room))
            return why = "warp " + w.id + " leads to " + w.to.stage + " room " + std::to_string(w.to.room) + ", which is not in the game", false;
    for (const auto& e : s.entries)
        if (!game_room(e.stage, e.room)) return why = "entry " + e.id + " is in " + e.stage + " room " + std::to_string(e.room) + ", which is not in the game", false;
    if (python.empty() || tool.empty() || data_dir.empty()) return why = "the stage builder is unavailable", false;
    dir = fs::path(data_dir).parent_path() / ".mod-stages" / name;
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec || fs::is_symlink(dir) || fs::is_symlink(dir.parent_path())) return why = "the stage cache folder is unavailable", false;
    std::string ground_error;
    auto ground = [&](const std::string& path) {
        fs::path p = package_dir;
        for (const auto& part : fs::path(path)) {
            p /= part;
            if (fs::is_symlink(p)) ground_error = "the package file " + path + " uses a symlink";
        }
        if (!fs::is_regular_file(p)) ground_error = (path.size() > 4 && path.substr(path.size() - 4) == ".png" ? "the texture picture " : "the ground model ") + path + " is missing";
        return p.string();
    };
    const Value recipe_value = recipe(s, name, names, ground);
    if (!ground_error.empty()) return why = ground_error, false;
    const fs::path recipe_path = dir / "recipe.json";
    if (!write_file(recipe_path, mods::json::dump(recipe_value))) return why = "the stage recipe could not be written", false;
    return true;
}

// The pictures the builder misses (its answer's "pack") packed into the stage cache folder (picture_packer.h): a few
// tenths of a second each, kept until the stage no longer uses them. `progress`: the file the overlay's line reads, or empty.
bool pack_pictures(const fs::path& dir, const Value& list, const std::string& progress, std::string& why) {
    std::error_code ec;
    const fs::path folder = dir / ".pictures";
    fs::create_directories(folder, ec);
    if (ec || fs::is_symlink(folder)) return why = "the folder for packed pictures is unavailable", false;
    const auto started = std::chrono::steady_clock::now();
    size_t done = 0, before = 0, after = 0;
    for (const auto& v : list.array) {
        const fs::path picture = fs::path(v.get("picture").string());
        const std::string file = v.get("file").string();
        if (file.empty() || file.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-") != std::string::npos || file.front() == '.')
            return why = "the stage builder asked for an unexpected picture", false;
        if (!progress.empty()) {
            Value p;
            p["picture"] = Value(double(++done));
            p["pictures"] = Value(double(list.array.size()));
            write_file(progress, mods::json::dump(p));
        }
        try {
            const std::string png = read_file(picture, guestmods::hud::kMaxRoomPictureFile);
            const auto pixels = guestmods::hud::decode_room_png(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(png.data()), png.size()));
            const auto packed = picture_packer::pack(pixels.rgba, pixels.width, pixels.height, v.get("srgb").boolean);
            if (!packed.levels) return why = picture.filename().string() + " can't be packed: its size", false;
            const auto bytes = picture_packer::file(packed, picture_packer::loss(pixels.rgba, packed));
            if (!write_file(folder / file, std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size())))
                return why = "the packed " + picture.filename().string() + " could not be written", false;
            before += mod_stages::override_bytes(pixels.width, pixels.height), after += bytes.size();
        } catch (const std::exception& e) {
            return why = picture.filename().string() + " can't be packed: " + e.what(), false;
        }
    }
    LOG("[mod-stages] %zu pictures packed for %s in %.1f s: %.1f MiB instead of %.1f", list.array.size(), dir.filename().string().c_str(),
        std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count(), double(after) / 1048576, double(before) / 1048576);
    return true;
}

// the builder on the stage's recipe (prepare): its result line; false with a reason. `extra`: more of its options
// (--cached-only: the stage cache's result or {"ok": false, "stale": true}; --progress FILE)
bool run_builder(const std::vector<std::string>& python, const std::string& tool, const fs::path& dir, const std::vector<std::string>& extra,
                 Value& result, std::string& why) {
    auto command = python;
    command.insert(command.end(), {tool, "--game", g_game_dir, "--recipe", (dir / "recipe.json").string(), "--out", dir.string()});
    command.insert(command.end(), extra.begin(), extra.end());
    host::ProcessResult process;
    for (bool packed = false;; packed = true) {
        process = host::run_process(command);
        const auto end = process.output.find_last_not_of("\r\n");
        result = Value();
        if (end != std::string::npos) {
            const auto line = process.output.rfind('\n', end);
            const auto begin = line == std::string::npos ? 0 : line + 1;
            try {
                result = mods::json::parse(process.output.substr(begin, end - begin + 1));
            } catch (...) {
            }
        }
        if (packed || result.get("pack").type != Value::Array) break;
        const auto progress = std::find(extra.begin(), extra.end(), "--progress");
        if (!pack_pictures(dir, result.get("pack"), progress == extra.end() ? std::string() : progress[1], why)) return false;
    }
    if (!process.error.empty() || result.get("ok").type != Value::Bool || process.code ||
        !(result.get("ok").boolean || (result.get("stale").type == Value::Bool && result.get("stale").boolean)))
        return why = "the stage builder failed: " + result.get("error").string(process.error.empty() ? "no result" : process.error), false;
    return true;
}
bool stale(const Value& result) { return !result.get("ok").boolean && result.get("stale").boolean; }

// the parts of a built stage its manifest gives (and its save group's number this session)
void describe(Built& b, const std::string& mod, const Stage& s, const std::string& name, const std::map<std::string, std::string>& names,
              const fs::path& dir) {
    b = Built{};
    b.info.mod = mod;
    b.info.id = s.id;
    b.info.name = name;
    b.info.entrance = s.entrance;
    b.stage = s;
    b.dir = dir.string();
    b.key = save_key(mod, s.id);
    b.group_key = save_key(mod, "group:" + s.save_group);
    b.names = names;
    {
        std::lock_guard lock(g_mutex);
        std::map<uint16_t, unsigned> seen;
        for (const auto* list : {&g_stages})
            for (const auto& o : *list) seen.emplace(o.group_key, o.group_index);
        for (const auto& o : g_pending) seen.emplace(o.group_key, o.group_index);
        auto it = seen.find(b.group_key);
        b.group_index = it != seen.end() ? it->second : unsigned(seen.size());
    }
    b.music_like = s.music_like;
    for (const auto& r : s.rooms) {
        b.info.rooms.push_back(r.room);
        for (const auto& sp : r.spawns) b.info.spawns.push_back({r.room, sp.point, sp.position, sp.angle});
    }
}

// a stage the builder is still making (background builds): its files are registered as held, so a read of them
// waits until they are there
void describe_waiting(Built& b, const std::string& mod, const Stage& s, const std::string& name, const std::map<std::string, std::string>& names,
                      const fs::path& dir) {
    describe(b, mod, s, name, names, dir);
    b.files[name + "_Stage.szs"] = (dir / (name + "_Stage.szs")).string();
    for (const auto& r : s.rooms) b.files[name + "_Room" + std::to_string(r.room) + ".szs"] = (dir / (name + "_Room" + std::to_string(r.room) + ".szs")).string();
    for (const auto& [file, path] : b.files) hold_file(file, path);
}

// the builder's result (run_builder) checked and the stage made of it, its files registered; false with a reason
bool assemble(const std::string& mod, const Stage& s, const std::string& name, const std::map<std::string, std::string>& names,
              const std::string& package_dir, const fs::path& dir, const Value& result, std::string& why, Built& b) {
    describe(b, mod, s, name, names, dir);
    b.package_dir = package_dir;
    for (const auto& [file, digest] : result.get("files").object) {
        b.digests[file] = digest.string();
        if (file.rfind(name + "_map", 0) == 0 && file.size() > 4 && file.substr(file.size() - 4) == ".png") continue;  // the map's pictures (below)
        const bool ours = file == name + "_Stage.szs" || (file.rfind(name + "_Room", 0) == 0 && file.size() > 4 && file.substr(file.size() - 4) == ".szs");
        if (!ours || !fs::is_regular_file(dir / file) || fs::is_symlink(dir / file)) return why = "the stage builder returned an unexpected file " + file, false;
        b.files[file] = (dir / file).string();
        register_file(file, b.files[file]);
    }
    if (!b.files.count(name + "_Stage.szs")) return why = "the stage builder wrote no stage archive", false;
    // the stage's shader template (docs/mod-stages.md, "Shaders"): prepared with the game's own by setup; a
    // shader cache prepared before the mod came compiles them during play until "Rebuild shader cache"
    if (!s.shaders.empty()) {
        const fs::path t = fs::path(package_dir) / s.shaders;
        std::error_code e;
        if (!fs::is_regular_file(t, e) || fs::is_symlink(t, e))
            LOG("[mod-stages] %s: its shader template %s is missing", s.id.c_str(), s.shaders.c_str());
        else {
            const std::string digest = mods::hash::sha256_file(t);
            bool prepared = false;
            try {
                std::ifstream f(fs::path(host::config_dir()) / "shader-prebuild" / "active.json");
                const Value active = mods::json::parse(std::string(std::istreambuf_iterator<char>(f), {}));
                for (const auto& h : active.get("identity").get("mod_templates").array) prepared |= h.string() == digest;
            } catch (...) {
            }
            LOG("[mod-stages] %s: its shader template %s %s", s.id.c_str(), s.shaders.c_str(),
                prepared ? "is in the prepared shader cache" : "is not prepared yet: setup's Repair prepares it (until then its shaders compile during play)");
        }
    }
    for (const auto& r : s.rooms)
        if (!b.files.count(name + "_Room" + std::to_string(r.room) + ".szs")) return why = "the stage builder wrote no archive of room " + std::to_string(r.room), false;
    if (s.map)
        for (const auto& room : result.get("rooms").array) {
            const Value& m = room.get("map");
            if (m.type != Value::Object) continue;
            Built::MapRoom mr;
            static std::atomic<uint32_t> next_revision{1};
            mr.revision = next_revision.fetch_add(1);
            mr.room = unsigned(room.get("room").number);
            mr.floor = int(m.get("floor").number);
            mr.x = m.get("x").number, mr.z = m.get("z").number, mr.units = m.get("units").number;
            const fs::path file = dir / m.get("file").string();
            if (fs::is_symlink(file) || !fs::is_regular_file(file) || fs::file_size(file) > (4u << 20)) continue;
            try {
                const std::string bytes = read_file(file, 4u << 20);
                auto pixels = guestmods::hud::decode_png(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()));
                mr.width = pixels.width, mr.height = pixels.height;
                mr.rgba = std::make_shared<std::vector<uint8_t>>(std::move(pixels.rgba));
            } catch (const std::exception& e) {
                LOG("[mod-stages] %s: the map picture of room %u is unreadable (%s)", s.id.c_str(), mr.room, e.what());
                continue;
            }
            for (const auto& sr : s.rooms) {
                if (sr.room != mr.room || sr.map_image.empty()) continue;
                // the package's own picture of the room ("map_image"), drawn over the area of its floor
                fs::path p = package_dir;
                bool linked = false;
                for (const auto& part : fs::path(sr.map_image)) linked |= fs::is_symlink(p /= part);
                try {
                    if (linked || !fs::is_regular_file(p) || fs::file_size(p) > (4u << 20)) throw std::runtime_error("missing or too large");
                    const std::string bytes = read_file(p, 4u << 20);
                    auto pixels = guestmods::hud::decode_png(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()));
                    if (pixels.width > 2048 || pixels.height > 2048) throw std::runtime_error("larger than 2048 x 2048");
                    mr.custom_width = pixels.width, mr.custom_height = pixels.height;
                    mr.custom = std::make_shared<std::vector<uint8_t>>(std::move(pixels.rgba));
                } catch (const std::exception& e) {
                    LOG("[mod-stages] %s: the map_image %s of room %u is not used (%s)", s.id.c_str(), sr.map_image.c_str(), mr.room, e.what());
                }
            }
            b.map_rooms.push_back(std::move(mr));
        }
    LOG("[mod-stages] %s: stage %s is %s (%zu rooms, %s)", mod.c_str(), s.id.c_str(), name.c_str(), s.rooms.size(),
        result.get("cached").boolean ? "from the stage cache" : "built from the game files");
    for (const auto& room : result.get("rooms").array) {
        LOG("[mod-stages] %s room %d: %d visible and %d collision triangles, archive %.1f MiB, %.1f MiB loaded with its rooms", name.c_str(),
            int(room.get("room").number), int(room.get("visible_triangles").number), int(room.get("collision_triangles").number),
            room.get("archive_bytes").number / 1048576.0, room.get("loaded_bytes").number / 1048576.0);
        for (const auto& p : room.get("pictures").array) {
            if (p.get("unpacked_bytes").type != Value::Number)
                LOG("[mod-stages] %s room %d: %s (%s) %.2f MiB, not packed", name.c_str(), int(room.get("room").number), p.get("file").string().c_str(),
                    p.get("format").string().c_str(), p.get("bytes").number / 1048576.0);
            else
                LOG("[mod-stages] %s room %d: %s (%s) %.2f MiB instead of %.2f; %.1f dB, texel %.2f, block %.2f%s", name.c_str(), int(room.get("room").number),
                    p.get("file").string().c_str(), p.get("format").string().c_str(), p.get("bytes").number / 1048576.0,
                    p.get("unpacked_bytes").number / 1048576.0, p.get("psnr").number, p.get("texel").number, p.get("block").number,
                    p.get("visible").boolean ? " (it can show)" : "");
        }
        if (const Value& was = room.get("loaded_unpacked_bytes"); was.type == Value::Number)
            LOG("[mod-stages] %s room %d: its rooms load %.1f MiB, %.1f with every picture as it is", name.c_str(), int(room.get("room").number),
                room.get("loaded_bytes").number / 1048576.0, was.number / 1048576.0);
        for (const auto& note : room.get("spawn_notes").array) {
            LOG("[mod-stages] %s: %s", s.id.c_str(), note.string().c_str());
            b.notes.push_back(note.string());
        }
        if (const Value& w = room.get("water"); w.type == Value::Object) {  // its water that drains or fills (mod_stages_water.h)
            char note[160];
            std::snprintf(note, sizeof note, "room %d's water: modelled at %.0f, goes to %.0f while its switch is on (%.0f units, %d triangles of its surface)",
                          int(room.get("room").number), w.get("height").number, w.get("level").number, w.get("travel").number,
                          int(w.get("surface_triangles").number));
            LOG("[mod-stages] %s: %s", s.id.c_str(), note);
            b.notes.push_back(note);
        }
    }
    // the builder's other remarks (the room archives loaded together against the game's memory for them)
    for (const auto& note : result.get("notes").array) {
        LOG("[mod-stages] %s: %s", s.id.c_str(), note.string().c_str());
        b.notes.push_back(note.string());
    }
    return true;
}

// one stage: its recipe, the builder, the result checked and registered; false with a reason
bool build(const std::string& mod, const Stage& s, const std::string& name, const std::map<std::string, std::string>& names,
           const std::string& package_dir, const std::string& data_dir, const std::vector<std::string>& python, const std::string& tool,
           std::string& why, Built& b) {
    fs::path dir;
    Value result;
    return prepare(s, name, names, package_dir, data_dir, python, tool, why, dir) && run_builder(python, tool, dir, {}, result, why) &&
           !stale(result) && assemble(mod, s, name, names, package_dir, dir, result, why, b);
}

// the mod save area records of the stage a Quest Log was saved in (story_mail_book.h)
void clear_resume(story_mail::Book& book) {
    for (unsigned r = 0; r < story_block::kAreaRecords; ++r) {
        const uint8_t kind = book.record_kind(r);
        if (kind == story_mail::kRecordStageResume || kind == story_mail::kRecordStageResumePoint) book.erase(kind, book.record_key(r));
    }
}

void write_next_stage(const std::string& name, unsigned room, unsigned point) {
    char text[8] = {};
    memcpy(text, name.data(), std::min<size_t>(name.size(), 7));
    for (int i = 0; i < 8; i++) st8(next_stage() + i, uint8_t(text[i]));
    st16(next_stage() + 8, uint16_t(point));
    st8(next_stage() + 10, uint8_t(room));
}
}  // namespace

namespace {
// ---- background builds ----------------------------------------------------------------------------------------
// At start-up a stage the stage cache can't give (a package installed or updated since the last start) is
// registered at once with its files held (mod_stages_files.h) and built by one worker thread while the game
// starts: the title screen comes up, the overlay says how far the build is, and only a read of the stage's files
// (entering it, a Quest Log saved in it) waits for them. The built stage takes its waiting entry's place on the
// game thread (apply_pending); a stage the builder fails on is left out there (g_dropped), its held files then read
// as missing. A package's stages can also be built ahead (prebuild), while the code mods compile.
struct Job {
    std::string mod, title;
    Stage stage;
    std::string name;
    std::map<std::string, std::string> names;
    std::string package_dir;
    std::vector<std::string> python;
    std::string tool;
    fs::path dir;
    bool ahead = false;  // prebuild: only fills the stage cache (the package's declare registers the stage)
};
// never destroyed: the worker may still wait on them while the process exits
std::mutex& g_jobs_mutex = *new std::mutex;
std::condition_variable& g_jobs_cv = *new std::condition_variable;
std::deque<Job>& g_jobs = *new std::deque<Job>;
bool g_worker = false;
unsigned g_unfinished = 0;  // jobs queued or running
// what the overlay says (under g_jobs_mutex)
struct BuildLine {
    bool building = false;
    std::string title, progress_file, text;
    unsigned rooms = 0;
    double read_at = 0;          // when the progress file was last read
    std::string after;           // the line once the build ended ("... is ready", or why it failed)
    double after_until = 0;
} g_build_line;
std::vector<std::string> g_dropped;  // stages the builder failed on, left out by the game thread (under g_mutex)
std::atomic<int> g_file_waits{0};    // reads waiting for a held file

double seconds_now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// the line over the game while a stage builds: "Building The Rime Observatory: room 5 of 14"
std::string progress_text(BuildLine& sh, double now) {
    if (now - sh.read_at >= 0.25 || sh.text.empty()) {
        sh.read_at = now;
        unsigned done = 0, rooms = sh.rooms;
        bool known = false;
        try {
            const Value v = mods::json::parse(read_file(sh.progress_file, 4096));
            if (v.get("pictures").type == Value::Number)
                return sh.text = "Building " + sh.title + ": picture " + std::to_string(int(v.get("picture").number)) + " of " + std::to_string(int(v.get("pictures").number));
            if (v.get("rooms").type == Value::Number) {
                rooms = unsigned(v.get("rooms").number), done = unsigned(v.get("done").number), known = true;
            }
        } catch (...) {
        }
        // nothing until the builder starts on the rooms (a stage the cache has turns out so at once)
        sh.text.clear();
        if (known && rooms)
            sh.text = "Building " + sh.title + (done >= rooms ? ": finishing" : ": room " + std::to_string(done + 1) + " of " + std::to_string(rooms));
    }
    if (sh.text.empty()) return {};
    return sh.text + (g_file_waits.load() > 0 ? " (the stage opens once it is built)" : "");
}

void register_progress_layer() {
    static bool registered = false;
    if (registered) return;
    registered = true;
    if (overlay::ext::sealed()) {
        LOG("[mod-stages] the overlay started already: the build's progress is in the log only");
        return;
    }
    overlay::ext::add_frame_layer({[](std::string& toast) {
                                       std::lock_guard lock(g_jobs_mutex);
                                       const double now = seconds_now();
                                       if (g_build_line.building) {
                                           if (auto text = progress_text(g_build_line, now); !text.empty()) toast = std::move(text);
                                       } else if (now < g_build_line.after_until) toast = g_build_line.after;
                                       return false;
                                   },
                                   [](float, float) { return false; }});
}

void run_job(Job& job) {
    const fs::path progress = job.dir / "progress.json";
    std::error_code ec;
    fs::remove(progress, ec);
    {
        std::lock_guard lock(g_jobs_mutex);
        g_build_line.building = true;
        g_build_line.title = job.title, g_build_line.progress_file = progress.string(), g_build_line.text.clear();
        g_build_line.rooms = unsigned(job.stage.rooms.size());
    }
    const double start = seconds_now();
    Value result;
    std::string why;
    Built b;
    bool ok = false;
    try {
        ok = run_builder(job.python, job.tool, job.dir, {"--progress", progress.string()}, result, why) &&
             (!stale(result) || (why = "the stage builder gave no stage", false)) &&
             (job.ahead || assemble(job.mod, job.stage, job.name, job.names, job.package_dir, job.dir, result, why, b));
    } catch (const std::exception& e) {
        ok = false, why = e.what();
    }
    fs::remove(progress, ec);
    const double took = seconds_now() - start;
    const bool built = !result.get("cached").boolean;  // not just taken from the stage cache
    if (job.ahead) {
        if (ok && !built) {
            std::lock_guard lock(g_jobs_mutex);
            g_build_line.building = false;
            return;
        }
        if (ok) LOG("[mod-stages] %s: stage %s (%s) built ahead in %.1f s", job.mod.c_str(), job.stage.id.c_str(), job.name.c_str(), took);
        else LOG("[mod-stages] %s: stage %s couldn't be built ahead (%s); its package's start builds it", job.mod.c_str(), job.stage.id.c_str(), why.c_str());
        std::lock_guard lock(g_jobs_mutex);
        g_build_line.building = false;
        if (ok) g_build_line.after = job.title + " is ready", g_build_line.after_until = seconds_now() + 4;
        return;
    }
    if (ok) {
        LOG("[mod-stages] %s: stage %s (%s) built in the background in %.1f s", job.mod.c_str(), job.stage.id.c_str(), job.name.c_str(), took);
        b.background = true;
        {
            std::lock_guard lock(g_mutex);
            g_pending.push_back(std::move(b));
        }
    } else {
        LOG("[mod-stages] %s: stage %s is left out: %s", job.mod.c_str(), job.stage.id.c_str(), why.c_str());
        drop_file(job.name + "_Stage.szs");
        for (const auto& r : job.stage.rooms) drop_file(job.name + "_Room" + std::to_string(r.room) + ".szs");
        std::lock_guard lock(g_mutex);
        g_dropped.push_back(job.name);
    }
    std::lock_guard lock(g_jobs_mutex);
    g_build_line.building = false;
    g_build_line.after = ok ? job.title + " is ready" : job.title + " couldn't be built (the log says why): " + why.substr(0, 120);
    g_build_line.after_until = seconds_now() + (ok ? 4 : 12);
}

void queue_job(Job job) {
    register_progress_layer();
    std::lock_guard lock(g_jobs_mutex);
    ++g_unfinished;
    g_jobs.push_back(std::move(job));
    if (!g_worker) {
        g_worker = true;
        std::thread([] {
            for (;;) {
                Job next;
                {
                    std::unique_lock lock(g_jobs_mutex);
                    g_jobs_cv.wait(lock, [] { return !g_jobs.empty(); });
                    next = std::move(g_jobs.front());
                    g_jobs.pop_front();
                }
                run_job(next);
                {
                    std::lock_guard lock(g_jobs_mutex);
                    --g_unfinished;
                }
                g_jobs_cv.notify_all();
            }
        }).detach();
    }
    g_jobs_cv.notify_all();
}

// the background builds done (the editor's rebuild runs the builder on the same folders)
void wait_jobs() {
    std::unique_lock lock(g_jobs_mutex);
    g_jobs_cv.wait(lock, [] { return g_unfinished == 0; });
}

// WWHD_MOD_STAGES_SYNC=1: start-up builds every stage before the game starts, as before background builds
bool background_builds() {
    const char* sync = std::getenv("WWHD_MOD_STAGES_SYNC");
    return !(sync && std::strcmp(sync, "1") == 0);
}

// the stage's title over the game: the package's name (and the stage's id when it has several)
std::string job_title(const Value& manifest, const std::string& mod, const Stage& s, size_t stages) {
    std::string title = manifest.get("name").string(mod);
    if (title.empty()) title = mod;
    return stages > 1 ? title + " (" + s.id + ")" : title;
}

void use_stage_sources() {
    static bool sources = false;
    if (!sources) {  // the editor's spawn points and the placement index read the stage cache too
        sources = true;
        editor::set_stage_archive_source(cached_file);
        story_world_placement::set_stage_archive_source(cached_file);
        // a guest thread waiting for a held file gives up its emulated core meanwhile
        set_file_wait([](bool begin) {
            if (begin) {
                ++g_file_waits;
                threads::block_begin();
            } else {
                threads::block_end();
                --g_file_waits;
            }
        });
    }
}

// a package's stage names (each stage id -> its game name)
std::map<std::string, std::string> stage_names(const std::string& mod, const std::vector<Stage>& list) {
    std::map<std::string, std::string> names;
    for (const auto& s : list) {
        const std::string name = allocate_name(mod, s.id, [&](const std::string& n) {
            if (game_stages(g_game_dir).count(n)) return true;
            for (const auto& [id, other] : names)
                if (other == n) return true;
            std::lock_guard lock(g_mutex);
            const Built* other = by_name(n);
            return other != nullptr && !(other->info.mod == mod && other->info.id == s.id);  // its own earlier build is no other
        });
        if (name.empty()) exception_report::raise("Stages " + mod + ": no free stage name");
        names[s.id] = name;
    }
    return names;
}

// a package's stages named and built; `live` (the editor's rebuild): queued for the game thread, else (start-up)
// added at once, a stage the stage cache can't give built in the background (above)
std::vector<BuildResult> declare_stages(const std::string& mod, const Value& manifest, const std::vector<Stage>& list, const std::string& package_dir,
                                        const std::string& data_dir, const std::vector<std::string>& python, const std::string& tool, bool live,
                                        bool swap_rooms = false, const std::string& only = {}) {
    std::vector<BuildResult> results;
    use_stage_sources();
    const auto names = stage_names(mod, list);
    const bool background = !live && background_builds();
    for (const auto& s : list) {
        BuildResult r;
        r.id = s.id, r.name = names.at(s.id);
        if (live && !only.empty() && s.id != only) {  // an editor's rebuild of one stage: the package's others are only named
            std::lock_guard lock(g_mutex);
            if (by_name(r.name)) continue;  // (a new one is built and added)
        }
        Built b;
        bool waiting = false;
        try {
            fs::path dir;
            Value result;
            r.ok = prepare(s, r.name, names, package_dir, data_dir, python, tool, r.error, dir) &&
                   run_builder(python, tool, dir, background ? std::vector<std::string>{"--cached-only"} : std::vector<std::string>{}, result, r.error);
            if (r.ok && background && stale(result)) {
                describe_waiting(b, mod, s, r.name, names, dir);
                queue_job(Job{mod, job_title(manifest, mod, s, list.size()), s, r.name, names, package_dir, python, tool, dir, false});
                LOG("[mod-stages] %s: stage %s is %s (%zu rooms): building it from the game files while the game starts", mod.c_str(), s.id.c_str(),
                    r.name.c_str(), s.rooms.size());
                waiting = true;
            } else if (r.ok) {
                r.ok = !stale(result) && assemble(mod, s, r.name, names, package_dir, dir, result, r.error, b);
            }
            if (!r.ok && r.error.empty()) r.error = "unknown";
        } catch (const std::exception& e) {
            r.ok = false, r.error = e.what();
        }
        if (!r.ok) {
            LOG("[mod-stages] %s: stage %s is left out: %s", mod.c_str(), s.id.c_str(), r.error.c_str());
            results.push_back(r);
            continue;
        }
        r.rooms = unsigned(b.info.rooms.size());
        r.notes = b.notes;
        if (waiting) r.notes.push_back("being built in the background");
        std::lock_guard lock(g_mutex);
        if (live) {
            // what changed against the stage it replaces (live rooms: the rooms swapped in where Link is)
            if (const Built* old = by_name(r.name)) {
                const auto digest = [](const Built& x, const std::string& f) {
                    const auto it = x.digests.find(f);
                    return it == x.digests.end() ? std::string() : it->second;
                };
                const std::string stage_file = r.name + "_Stage.szs";
                b.stage_changed = digest(b, stage_file).empty() || digest(b, stage_file) != digest(*old, stage_file);
                for (const auto& room : s.rooms) {
                    const std::string f = r.name + "_Room" + std::to_string(room.room) + ".szs";
                    if (digest(b, f).empty() || digest(b, f) != digest(*old, f)) b.rooms_changed.push_back(room.room);
                }
            } else {
                b.stage_changed = true;
            }
            b.swap_rooms = swap_rooms;
            r.stage_changed = b.stage_changed, r.rooms_changed = b.rooms_changed;
        }
        // (an editor's rebuild of one stage: the package's others were built for their names only and stay as they are,
        // a new one is added; not queued at all, as the game thread may take the queue at any time)
        if (live && (only.empty() || s.id == only || !by_name(r.name))) g_pending.push_back(std::move(b));
        else if (live) continue;
        else g_stages.push_back(std::move(b));
        results.push_back(r);
    }
    {
        std::lock_guard lock(g_mutex);
        note_enemy_overrides();
    }
    return results;
}
}  // namespace

void declare(const std::string& mod, const Value& manifest, const std::string& package_dir, const std::string& data_dir,
             const std::vector<std::string>& python, const std::string& tool, const std::string& game_dir) {
    std::vector<Stage> list;
    std::string why;
    if (!parse(manifest, list, why)) exception_report::raise("Stages " + mod + ": " + why);
    if (list.empty()) return;
    g_game_dir = game_dir;
    g_manifests[mod] = manifest;
    declare_stages(mod, manifest, list, package_dir, data_dir, python, tool, false);
}

void prebuild(const std::string& mod, const Value& manifest, const std::string& package_dir, const std::string& data_dir,
              const std::vector<std::string>& python, const std::string& tool, const std::string& game_dir) {
    if (!background_builds() || python.empty() || tool.empty()) return;
    std::vector<Stage> list;
    std::string why;
    if (!parse(manifest, list, why) || list.empty()) return;  // declare says why
    g_game_dir = game_dir;
    try {
        const auto names = stage_names(mod, list);
        for (const auto& s : list) {
            fs::path dir;
            // queued without a look at the stage cache (that look is the builder's own first step, in the background):
            // a stage the cache has costs the start nothing more
            if (!prepare(s, names.at(s.id), names, package_dir, data_dir, python, tool, why, dir)) continue;
            queue_job(Job{mod, job_title(manifest, mod, s, list.size()), s, names.at(s.id), names, package_dir, python, tool, dir, true});
        }
    } catch (const std::exception& e) {
        LOG("[mod-stages] %s: the stages aren't built ahead: %s", mod.c_str(), e.what());
    }
}

std::vector<BuildResult> rebuild(const std::string& mod, const Value& manifest, const std::string& package_dir, const std::string& data_dir,
                                 const std::string& game_dir, const std::string& only, bool swap_rooms) {
    std::vector<Stage> list;
    std::string why;
    if (!parse(manifest, list, why)) return {BuildResult{"", "", why}};
    g_manifests[mod] = manifest;
    if (!only.empty()) {
        std::vector<Stage> one;
        for (const auto& s : list)
            if (s.id == only) one.push_back(s);
        if (one.empty()) return {BuildResult{only, "", "the package declares no stage \"" + only + "\""}};
        // its exits and warps may name the package's other stages: their names come with them
        for (const auto& s : list)
            if (s.id != only) one.push_back(s);
        list.swap(one);
    }
    if (g_game_dir.empty()) g_game_dir = game_dir;
    std::vector<std::string> python;
    std::string tool;
    try {
        const auto bridge = guestmods::BuildBridge::installed(std::string(),false);
        python = bridge.tool_python();
        tool = (std::filesystem::path(bridge.builder).parent_path().parent_path() / "story_mods" / "stage_builder.py").string();
    } catch (const std::exception& e) {
        return {BuildResult{only, "", std::string("the stage builder is unavailable: ") + e.what()}};
    }
    wait_jobs();  // a start-up build of the package's stages first (the same stage cache folders)
    auto results = declare_stages(mod, manifest, list, package_dir, data_dir, python, tool, true, swap_rooms, only);
    if (!only.empty()) std::erase_if(results, [&](const BuildResult& r) { return r.id != only; });
    return results;
}

void set_story_actions(std::function<bool(const std::string&, const std::vector<story_notebook::StoryAction>&)> run) { g_story_actions = std::move(run); }

bool declared() {
    std::lock_guard lock(g_mutex);
    return !g_stages.empty();
}

std::vector<Info> stages() {
    std::lock_guard lock(g_mutex);
    std::vector<Info> out;
    for (const auto& b : g_stages) out.push_back(b.info);
    for (const auto& b : g_pending)  // rebuilt, about to take effect: a warp may name them already
        if (std::none_of(out.begin(), out.end(), [&](const Info& i) { return i.name == b.info.name; })) out.push_back(b.info);
    return out;
}

bool find(const std::string& name, Info& out) {
    std::lock_guard lock(g_mutex);
    const Built* b = by_name(name);
    if (!b) return false;
    out = b->info;
    return true;
}

std::string resolve(const std::string& reference) {
    std::lock_guard lock(g_mutex);
    if (reference.rfind("stage:", 0) == 0) {
        const std::string rest = reference.substr(6);
        const size_t slash = rest.find('/');
        if (slash == std::string::npos) return {};
        for (const auto& b : g_stages)
            if (b.info.mod == rest.substr(0, slash) && b.info.id == rest.substr(slash + 1)) return b.info.name;
        return {};
    }
    return by_name(reference) ? reference : std::string();
}

bool missing(const std::string& stage) {
    if (!allocated_name(stage)) return false;
    {
        std::lock_guard lock(g_mutex);
        if (by_name(stage)) return false;
    }
    std::error_code ec;
    return g_game_dir.empty() || !fs::is_regular_file(fs::path(g_game_dir) / "content" / "Common" / "Stage" / (stage + "_Stage.szs"), ec);
}

bool exists(const std::string& stage) {
    if (stage.empty() || stage.size() > 7) return false;
    for (const char ch : stage)
        if (!std::isalnum((unsigned char)ch) && ch != '_') return false;  // (never a path)
    std::lock_guard lock(g_mutex);
    if (by_name(stage)) return true;
    // the game's own, loose or packed (the sea's Stage archive is in a pack). g_game_dir is only set when a mod
    // brings stages, so without one the game's folder is the configured one
    return game_stages(g_game_dir.empty() ? config::game_dir : g_game_dir).count(stage) != 0;
}

void hide_map_for_rebuild();
// the editor's rebuilt stages take effect here, on the game thread; the stage Link is in loads again
// and the start-up's background builds take their waiting entries' places (or leave a stage the builder failed on out)
void apply_pending() {
    std::vector<Built> pending;
    std::vector<std::string> dropped;
    {
        std::lock_guard lock(g_mutex);
        if (g_pending.empty() && g_dropped.empty()) return;
        pending.swap(g_pending);
        dropped.swap(g_dropped);
    }
    for (const auto& name : dropped) {
        std::lock_guard lock(g_mutex);
        std::erase_if(g_stages, [&](const Built& b) { return b.info.name == name; });
    }
    if (!dropped.empty()) note_enemy_overrides();
    if (pending.empty()) return;
    hide_map_for_rebuild();
    const std::string here = current_stage();
    bool reload = false;
    std::vector<unsigned> swap;  // live rooms: the rebuilt rooms of the stage Link is in, swapped in where he is
    for (auto& b : pending) {
        if (b.background) LOG("[mod-stages] %s: stage %s (%s) is built: its map and notes are in", b.info.mod.c_str(), b.info.id.c_str(), b.info.name.c_str());
        else LOG("[mod-stages] %s: stage %s (%s) rebuilt", b.info.mod.c_str(), b.info.id.c_str(), b.info.name.c_str());
        reload |= b.info.name == here;
        if (!b.background && b.info.name == here && (b.swap_rooms || !b.stage_changed)) {
            swap.insert(swap.end(), b.rooms_changed.begin(), b.rooms_changed.end());
            if (b.stage_changed)
                LOG("[mod-stages] %s: its Stage archive changed too (the stage's own parts: its room table, lights, events): they "
                    "take effect the next time Link enters the stage; the rooms are swapped in now", b.info.name.c_str());
        }
        std::lock_guard lock(g_mutex);
        Built* old = nullptr;
        for (auto& o : g_stages)
            if (o.info.name == b.info.name) old = &o;
        if (old) *old = std::move(b);
        else g_stages.push_back(std::move(b));
    }
    note_enemy_overrides();
    // the editor loads the stage again where Link stands when its Stage archive changed (its reload_room, which waits
    // for him to be free); otherwise its changed rooms are swapped in where he is (live rooms)
    (void)reload;
    for (unsigned room : swap) live::queue(here, room, "rebuilt");
}

// An updraft entry: the wind lifts Link (the game's own fall, held up as the moon jump cheat does) until he is
// `height` above where he stepped in, then the stage takes over with a fade.
struct Lift {
    bool on = false;
    std::string name, id, room_key;  // the stage, the entry, the game room it is in
    unsigned room = 0, point = 0;
    float start_y = 0, height = 0;
    unsigned steps = 0;  // 30 Hz steps since it began
} g_lift;
constexpr uint32_t kLinkProc = 0x65F0, kLinkSpeedY = 0x340, kLinkPosY = 0x318, kLinkGroundFlags = 0x834, kLinkFallHeight = 0x6A48;  // cheats.cpp's
constexpr uint32_t kProcFall = 0x27;
constexpr float kLiftSpeed = 18.f;      // units a 30 Hz step (the moon jump's is 25)
constexpr unsigned kLiftMaxSteps = 300;  // ten seconds: a lift that can't rise (a ceiling) still ends

void enter(const std::string& name, unsigned room, unsigned point, uint8_t wipe) {
    write_next_stage(name, room, point);
    st8(next_stage() + 11, 0xFF);  // layer: the game's choice
    st8(next_stage() + 13, wipe);
    st8(next_stage() + 12, 1);     // enabled
}

void watch_stage_events();
void water_tick(Cpu* c);
void camera_zone_tick();
void crystal_tick();
void group_tick();
// A room's point lights ("point_lights", docs/mod-stages.md "Point lights"): the game's own point lights, as a lantern's
// (daEp: a LIGHT_INFLUENCE registered with dKy_plight_set, which the room model's and the actors' lighting take the
// nearest of; position, colour (s16, a lantern 600/400/120), power, fluctuation, the table index the game writes). The
// port keeps one in guest memory per declared light and registers it each step it is on (the call returns when it is in
// the table already); a light that is off (another stage or a room not loaded with Link's, daytime for a night_only one) stays
// in the table with no power and no colour, so no slot is ever freed by an index that might be stale.
constexpr uint32_t kLightBytes = lights::kBytes;  // the HD game's light record (mod_stages_lights.h)
struct PointLightSlot { uint32_t at = 0; bool registered = false; };
std::map<std::string, PointLightSlot> g_point_lights;  // "<game stage>/<room>/<id>"
void point_light_tick(Cpu* c) {
    const auto p = ss::link_place();
    const uint32_t save = ld32(GD(0x101F84DC));
    const float hour = save ? u32_as_f32(ld32(save + 0x44)) / 15.0f : 12.0f;
    const bool night = hour < 6.0f || hour >= 18.0f;
    for (const auto& b : g_stages) {
        const bool here_stage = p.valid && p.stage == b.info.name;
        const auto loaded = here_stage ? loaded_rooms(b.stage, unsigned(p.room)) : std::vector<unsigned>{};
        for (const auto& r : b.stage.rooms)
            for (const auto& l : r.point_lights) {
                const std::string key = b.info.name + "/" + std::to_string(r.room) + "/" + l.id;
                auto& slot = g_point_lights[key];
                const bool on = here_stage && std::find(loaded.begin(), loaded.end(), r.room) != loaded.end() && (!l.night_only || night);
                if (!slot.at) {
                    if (!on) continue;
                    slot.at = mem::host_alloc(kLightBytes, 16);
                    std::memset(mem::ptr(slot.at), 0, kLightBytes);
                }
                lights::write(static_cast<uint8_t*>(mem::ptr(slot.at)), l, on);
                // every step it is on, as the game's lanterns do in their execute (the call returns at once when it is in the
                // table; a stage change empties the table)
                if (on) guest_call(c, GC(0x025564B4), {slot.at});  // dKy_plight_set
                if (on && !slot.registered) {
                    slot.registered = true;
                    LOG("[mod-stages] point light %s on (#%02x%02x%02x x %.2f, %.1f m%s)", key.c_str(), l.colour[0], l.colour[1], l.colour[2], l.intensity,
                        l.radius_m, l.night_only ? ", at night" : "");
                }
            }
    }
}
// the stages' enemies with their own health or speed (enemy_overrides.h): the game's actors their rooms create, known by
// their stage, home room and place. Its health once, as it is first seen (its own create has set the game's); its speed
// as each step's ground move, from where it stood after the last step to where its own execute put it now.
void enemy_override_tick() {
    const auto in_mem2 = [](uint32_t a, uint32_t bytes) { return a >= mem::kMem2Start && bytes <= mem::kMem2End - mem::kMem2Start && a <= mem::kMem2End - bytes; };
    if (enemy_overrides::stage_enemies().empty()) return;
    struct Seen { std::array<float, 3> last{}; unsigned steps = 0; double own = 0, taken = 0; };
    static std::map<uint32_t, Seen> seen;  // by process id
    static std::string stage_seen;
    const std::string stage = current_stage();
    if (stage != stage_seen) seen.clear(), stage_seen = stage;
    constexpr uint32_t kHome = 0x2EC, kHomeRoom = kHome + 0x12, kPos = 0x314, kHealth = 0x3A1, kMaxHealth = 0x3A0;
    std::set<uint32_t> alive;
    uint32_t n = ld32(GD(0x101F3328));  // g_fopAcTg_Queue
    for (int k = 0; k < 4096 && in_mem2(n, 0x14); ++k, n = ld32(n + 8)) {
        const uint32_t actor = ld32(n + 0xC);
        if (!in_mem2(actor, 0x400)) continue;
        const int8_t room = int8_t(ld8(actor + kHomeRoom));
        if (room < 0) continue;
        const auto* e = enemy_overrides::stage_enemy(stage, unsigned(room), {float(ldf32(actor + kHome)), float(ldf32(actor + kHome + 4)), float(ldf32(actor + kHome + 8))});
        if (!e) continue;
        // the enemy itself, not its weapon or another actor placed with it at the same home: its class's own execute
        // (d_a_bk, d_a_tn, d_a_cc, d_a_ki: their process methods)
        const uint32_t methods = ld32(actor + 0xF0);
        const uint32_t execute = e->kind == "bokoblin" ? GC(0x0209BD1C) : e->kind == "darknut" ? GC(0x024BD170) : e->kind == "chuchu" ? GC(0x0210DD3C) : e->kind == "keese" ? GC(0x0219AAE8) : 0;
        if (!in_mem2(methods, 0x10) || !execute || ld32(methods + 8) != execute) continue;
        const uint32_t pid = ld32(actor + 4);
        alive.insert(pid);
        std::array<float, 3> now{float(ldf32(actor + kPos)), float(ldf32(actor + kPos + 4)), float(ldf32(actor + kPos + 8))};
        auto it = seen.find(pid);
        if (it == seen.end() && int8_t(ld8(actor + kHealth)) == 0) continue;  // its own create hasn't set its health yet
        if (it == seen.end()) {
            if (e->values.health >= 0) {
                const int was = int8_t(ld8(actor + kHealth));
                st8(actor + kHealth, uint8_t(e->values.health));
                st8(actor + kMaxHealth, uint8_t(e->values.health));
                LOG("[enemy-overrides] %s room %d: the %s at %.0f,%.0f: health %d (the game's %d)", stage.c_str(), room, e->kind.c_str(), e->position[0], e->position[2], e->values.health, was);
            }
            if (e->values.speed != 1) LOG("[enemy-overrides] %s room %d: the %s at %.0f,%.0f: speed x%.2f", stage.c_str(), room, e->kind.c_str(), e->position[0], e->position[2], e->values.speed);
            seen[pid].last = now;
            continue;
        }
        const float odx = now[0] - it->second.last[0], odz = now[2] - it->second.last[2], own = std::sqrt(odx * odx + odz * odz);
        if (enemy_overrides::scale_step(it->second.last, now, e->values.speed)) {
            stf32(actor + kPos, now[0]);
            stf32(actor + kPos + 8, now[2]);
        }
        if (own <= enemy_overrides::kLongStep) {  // the distance its own code moved it, and the distance it went
            const float tdx = now[0] - it->second.last[0], tdz = now[2] - it->second.last[2];
            it->second.own += own, it->second.taken += std::sqrt(tdx * tdx + tdz * tdz);
        }
        it->second.last = now;
        static const bool trace = std::getenv("WWHD_ENEMY_OVERRIDE_TRACE") != nullptr;  // its place every 15 steps
        if (trace && ++it->second.steps % 15 == 0)
            LOG("[enemy-overrides] %s room %d: the %s from %.0f,%.0f: step %u at %.1f,%.1f,%.1f health %d; went %.0f (its own code moved it %.0f)", stage.c_str(), room,
                e->kind.c_str(), e->position[0], e->position[2], it->second.steps, now[0], now[1], now[2], int(int8_t(ld8(actor + kHealth))), it->second.taken, it->second.own);
    }
    std::erase_if(seen, [&](const auto& p) { return !alive.count(p.first); });
}
void logic(Cpu* c) {
    apply_pending();
    if (g_stages.empty()) return;
    live::tick(c);
    enemy_override_tick();
    point_light_tick(c);
    draw_map(c);
    watch_stage_events();
    water_tick(c);
    camera_zone_tick();
    crystal_tick();
    group_tick();
    static std::string last_room;
    static std::set<std::string> armed;  // entries Link was outside of since he came into the room
    const auto p = ss::link_place();
    if (!p.valid) return;
    const std::string room_key = p.stage + "/" + std::to_string(p.room);
    if (room_key != last_room) {
        last_room = room_key;
        armed.clear();  // arriving inside a box (back from the stage, say) takes nobody anywhere
        g_lift.on = false;
    }
    if (g_lift.on) {
        if (p.pos[1] >= g_lift.start_y + g_lift.height || g_lift.steps >= kLiftMaxSteps) {
            g_lift.on = false;
            enter(g_lift.name, g_lift.room, g_lift.point, 0);
            LOG("[mod-stages] updraft %s: Link rose %.0f units in %u steps; into %s room %u point %u", g_lift.id.c_str(), p.pos[1] - g_lift.start_y,
                g_lift.steps, g_lift.name.c_str(), g_lift.room, g_lift.point);
        }
        return;
    }
    for (const auto& b : g_stages)
        for (const auto& e : b.stage.entries) {
            if (e.stage != p.stage || int(e.room) != p.room) continue;
            const std::string key = b.info.name + "/" + e.id;
            if (!inside(e, p.pos[0], p.pos[1], p.pos[2])) {
                armed.insert(key);
                continue;
            }
            if (!armed.count(key) || !ss::control_problem().empty()) continue;
            armed.erase(key);
            run_then(b.info.mod, e.then, "entry " + e.id);
            if (e.style == "updraft") {
                g_lift = Lift{true, b.info.name, e.id, room_key, e.to_room, e.to_point, p.pos[1], float(e.height), 0};
                LOG("[mod-stages] updraft %s/%s: the wind lifts Link (%.0f units)", b.info.mod.c_str(), e.id.c_str(), e.height);
                return;
            }
            enter(b.info.name, e.to_room, e.to_point, 0);  // wipe: fade (a hole's too: he falls on through the dark into the stage)
            LOG("[mod-stages] %s %s/%s: Link %s %s (%s room %u point %u)", e.style == "hole" ? "hole" : "entry", b.info.mod.c_str(), e.id.c_str(),
                e.style == "hole" ? "falls into" : "goes into", b.info.id.c_str(), b.info.name.c_str(), e.to_room, e.to_point);
            return;
        }
    // the checkpoints of the stage Link is in: standing in one makes its place where he comes back after a fall, as the
    // game's doors and his own arrival set it (dSv_restart_c::setRoom: the room, the place and the heading)
    for (const auto& b : g_stages) {
        if (b.info.name != p.stage) continue;
        for (const auto& cp : b.stage.checkpoints) {
            if (int(cp.room) != p.room || !inside(cp, p.pos[0], p.pos[1], p.pos[2])) continue;
            const uint32_t save = ld32(kSavePtr);
            if (!save) break;
            const uint32_t restart = save + 0x20 + 0x1128;  // dSv_info_c::mRestart
            const int16_t angle = int16_t(std::lround(cp.angle * 32768.0 / 180.0));
            const bool same = int8_t(ld8(restart)) == int8_t(cp.room) && std::fabs(ldf32(restart + 0x18) - float(cp.position.x)) < 1 &&
                              std::fabs(ldf32(restart + 0x20) - float(cp.position.z)) < 1 && int16_t(ld16(restart + 0x16)) == angle;
            if (same) continue;
            st8(restart, uint8_t(int8_t(cp.room)));  // mRestartRoom
            stf32(restart + 0x18, float(cp.position.x)), stf32(restart + 0x1C, float(cp.position.y)), stf32(restart + 0x20, float(cp.position.z));  // mRestartPos
            st16(restart + 0x16, uint16_t(angle));  // mRestartAngle
            LOG("[mod-stages] checkpoint %s/%s: a fall now brings Link back here (room %u)", b.info.id.c_str(), cp.id.c_str(), cp.room);
        }
    }
    // the return warps of the stage Link is in
    for (const auto& b : g_stages) {
        if (b.info.name != p.stage) continue;
        for (const auto& w : b.stage.warps) {
            if (int(w.room) != p.room) continue;
            const std::string key = b.info.name + "/warp/" + w.id;
            // a warp that waits for a chest (the boss room's heart container): closed counts as outside, so it
            // takes Link once he steps into it with the chest open
            const bool in = inside(w, p.pos[0], p.pos[1], p.pos[2]);
            static std::set<std::string> told;  // a warp that waits: said once each time Link stands in it
            if (in && w.after_flag >= 0 && !chest_open(unsigned(w.after_flag))) {
                if (told.insert(key).second) LOG("[mod-stages] warp %s/%s waits for chest %s to be opened", b.info.id.c_str(), w.id.c_str(), w.after.c_str());
                armed.insert(key);
                continue;
            }
            if (!in) {
                told.erase(key);
                armed.insert(key);
                continue;
            }
            if (!armed.count(key) || !ss::control_problem().empty()) continue;
            armed.erase(key);
            const std::string to = !w.to.own ? w.to.stage : w.to.stage.empty() ? b.info.name : b.names.at(w.to.stage);
            run_then(b.info.mod, w.then, "warp " + w.id);
            enter(to, w.to.room, w.to.point, 9);  // wipe: the warp light (the game's own cave exits and its turn restart use it)
            LOG("[mod-stages] warp %s/%s: Link goes to %s room %u point %u", b.info.id.c_str(), w.id.c_str(), to.c_str(), w.to.room, w.to.point);
            return;
        }
    }
}

Value templates(const std::string& game_dir, std::string& why) {
    static Value cached;
    static std::mutex mu;
    std::lock_guard lock(mu);
    if (cached.type == Value::Array) return cached;
    std::vector<std::string> command;
    try {
        const auto bridge = guestmods::BuildBridge::installed(std::string(),false);
        command = bridge.tool_python();
        command.push_back((std::filesystem::path(bridge.builder).parent_path().parent_path() / "story_mods" / "stage_builder.py").string());
    } catch (const std::exception& e) {
        return why = std::string("the stage builder is unavailable: ") + e.what(), Value();
    }
    command.insert(command.end(), {"--game", g_game_dir.empty() ? game_dir : g_game_dir, "--templates"});
    const auto process = host::run_process(command);
    Value result;
    try {
        result = mods::json::parse(process.output);
    } catch (...) {
    }
    if (!process.error.empty() || process.code || !result.get("ok").boolean || result.get("templates").type != Value::Array)
        return why = "the stage builder could not list the templates: " + result.get("error").string(process.error.empty() ? "no result" : process.error), Value();
    cached = result.get("templates");
    for (auto& t : cached.array) t["music"] = music_allowed(t.get("stage").string());  // its music can be borrowed (music_like)
    return cached;
}

Value kit_materials(const std::string& game_dir, const std::string& stage, unsigned room, std::string& why) {
    if (stage.empty() || stage.size() > 8 || stage.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") != std::string::npos || room > 63)
        return why = "a kit room is a stage of the game and a room number", Value();
    std::vector<std::string> command;
    try {
        const auto bridge = guestmods::BuildBridge::installed(std::string(),false);
        command = bridge.tool_python();
        command.push_back((std::filesystem::path(bridge.builder).parent_path().parent_path() / "story_mods" / "stage_builder.py").string());
    } catch (const std::exception& e) {
        return why = std::string("the stage builder is unavailable: ") + e.what(), Value();
    }
    command.insert(command.end(), {"--game", g_game_dir.empty() ? game_dir : g_game_dir, "--kit-materials", stage + ":" + std::to_string(room)});
    const auto process = host::run_process(command);
    Value result;
    try {
        result = mods::json::parse(process.output);
    } catch (...) {
    }
    if (!process.error.empty() || process.code || !result.get("ok").boolean)
        return why = "the kit room's materials can't be listed: " + result.get("error").string(process.error.empty() ? "no result" : process.error), Value();
    result.object.erase("ok");
    return result;
}

Value export_glb(const std::string& game_dir, const std::string& out, const std::vector<std::string>& what, std::string& why) {
    std::vector<std::string> command;
    try {
        const auto bridge = guestmods::BuildBridge::installed(std::string(),false);
        command = bridge.tool_python();
        command.push_back((std::filesystem::path(bridge.builder).parent_path().parent_path() / "story_mods" / "export_glb.py").string());
    } catch (const std::exception& e) {
        return why = std::string("the exporter is unavailable: ") + e.what(), Value();
    }
    command.insert(command.end(), {"--game", g_game_dir.empty() ? game_dir : g_game_dir, "--out", out, "--json"});
    command.insert(command.end(), what.begin(), what.end());
    const auto process = host::run_process(command);
    Value result;
    try {
        const auto end = process.output.find_last_not_of("\r\n");
        const auto line = end == std::string::npos ? std::string::npos : process.output.rfind('\n', end);
        result = mods::json::parse(process.output.substr(line == std::string::npos ? 0 : line + 1));
    } catch (...) {
    }
    if (!process.error.empty() || process.code || !result.get("ok").boolean)
        return why = "the export failed: " + result.get("error").string(process.error.empty() ? "no result" : process.error), Value();
    result.object.erase("ok");
    return result;
}

bool enter_stage(const std::string& mod, const std::string& id, unsigned room, unsigned point) {
    for (const auto& b : g_stages) {
        if (b.info.mod != mod || b.info.id != id) continue;
        bool spawn = false;
        for (const auto& sp : b.info.spawns) spawn |= sp.room == room && sp.point == point;
        if (!spawn) {
            LOG("[mod-stages] %s: the stage action names room %u point %u, which stage %s has no spawn at", mod.c_str(), room, point, id.c_str());
            return false;
        }
        g_lift.on = false;
        enter(b.info.name, room, point, 0);
        LOG("[mod-stages] %s: a stage action takes Link into %s (%s room %u point %u)", mod.c_str(), id.c_str(), b.info.name.c_str(), room, point);
        return true;
    }
    LOG("[mod-stages] %s: the stage action names stage %s, which is not built", mod.c_str(), id.c_str());
    return false;
}

// The rooms of the room Link is in. The game loads them (its room list, the stage.dzs RTBL row: the rooms behind its
// doors and the rooms joined to it) from the floor under Link: dStage_RoomCheck (025C35E8, from daPy_lk_c's step)
// takes the floor polygon's room and its group's room-list number, and loadRoom (025C34AC) creates the rooms of that
// list that are not there yet. On entering a stage only the start room is made. A moving piece's collision (the floor
// spikes' plates, a platform, a lift: the game's object collision) has no room-list number, so while Link has stood
// only on such a piece since he arrived (a warp, a continue, a stage change onto it) the rooms behind the doors were
// never made: a door's scene then waits for its far room for ever (d_a_door10 openProc: the lock opens, the door never
// rises; the boss door of a mod stage whose landing has floor spikes). In a mod stage the room list of the stay room
// is loaded here as the game's floor check would (a mod stage's row n is room n: stage_builder.py, rooms 0, 1, ...).
// Nothing happens while a room is being made or removed, or when the rows' rooms are all there (the game's own check
// then does the same each step), so walking onto the floor is unchanged.
constexpr uint32_t kRoomStride = 0x22C;
uint8_t room_flags(int room) { return ld8(GD(0x1047E8E8) + uint32_t(room) * kRoomStride); }  // 1 loaded, 2 loading, 4 removing, 8 hidden
// the stay room's room list (the stage.dzs RTBL row of dStage_roomControl_c::mStayNo): its count and its rooms (bytes,
// the room number in the low 6 bits); 0 when there is none
uint32_t stay_room_list(Cpu* c, uint32_t& num) {
    num = 0;
    const int stay = int8_t(ld8(GD(0x1047E6C8)));  // dStage_roomControl_c::mStayNo
    if (stay < 0 || stay >= 64) return 0;
    const uint32_t stage = play() + GI(0x5150);  // play.mStageData (dStage_stageDt_c, vtable first; play at +0x12A0)
    const uint32_t vtbl = ld32(stage);
    if (vtbl < mem::kMem2Start || vtbl >= mem::kMem2End) return 0;
    const Cpu saved = *c;
    const uint32_t read = guest_call(c, ld32(vtbl + 0x60 + 4), {stage});  // getRoom: roomRead_class {num, entries}
    *c = saved;
    if (read < mem::kMem2Start || read >= mem::kMem2End || stay >= int32_t(ld32(read))) return 0;
    const uint32_t entry = ld32(ld32(read + 4) + uint32_t(stay) * 4);  // roomRead_data_class {num, reverb, time, -, rooms}
    if (entry < mem::kMem2Start || entry >= mem::kMem2End) return 0;
    num = ld8(entry);
    return ld32(entry + 4);
}
void load_stay_rooms(Cpu* c) {
    const int stay = int8_t(ld8(GD(0x1047E6C8)));  // dStage_roomControl_c::mStayNo
    if (stay < 0 || stay >= 64 || !by_name(current_stage())) return;
    for (int i = 0; i < 64; ++i)
        if (room_flags(i) & 6) return;
    uint32_t num = 0;
    const uint32_t list = stay_room_list(c, num);
    if (!list) return;
    bool missing = false;
    for (uint32_t k = 0; k < num; ++k) missing |= !(room_flags(ld8(list + k) & 0x3F) & 1);
    if (!missing) return;
    static int logged = 0;
    if (logged++ < 8) LOG("[mod-stages] room %d: its room list loaded (Link on ground without one, a moving piece)", stay);
    const Cpu saved = *c;
    guest_call(c, GC(0x025C34AC), {play() + GI(0x51CC), num, list});  // play.mRoomCtrl: dStage_roomControl_c::loadRoom
    *c = saved;
}

// live rooms (mod_stages_live.cpp): the stay room's list loaded again (the game's loadRoom, as Link's floor check calls
// it) to make a deleted room again; `listed`: whether `room` is in that list
void load_rooms_again(Cpu* c, unsigned room, bool& listed) {
    listed = false;
    uint32_t num = 0;
    const uint32_t list = stay_room_list(c, num);
    if (!list) return;
    for (uint32_t k = 0; k < num; ++k) listed |= (ld8(list + k) & 0x3F) == room;
    if (!listed) return;
    const Cpu saved = *c;
    guest_call(c, GC(0x025C34AC), {play() + GI(0x51CC), num, list});  // dStage_roomControl_c::loadRoom
    *c = saved;
}
bool room_listed(Cpu* c, unsigned room) {
    uint32_t num = 0;
    const uint32_t list = stay_room_list(c, num);
    for (uint32_t k = 0; list && k < num; ++k)
        if ((ld8(list + k) & 0x3F) == room) return true;
    return false;
}

bool live_source(const std::string& name, LiveSource& out) {
    std::lock_guard lock(g_mutex);
    const Built* b = by_name(name);
    if (!b || b->package_dir.empty()) return false;
    out = LiveSource{};
    out.mod = b->info.mod, out.id = b->info.id, out.name = name, out.package_dir = b->package_dir;
    out.inputs.push_back((fs::path(b->package_dir) / "manifest.json").string());
    // the package files its recipe names (the rooms' ground models and pictures)
    std::set<std::string> seen;
    recipe(b->stage, name, b->names, [&](const std::string& path) {
        const std::string full = (fs::path(b->package_dir) / path).string();
        if (seen.insert(full).second) out.inputs.push_back(full);
        return full;
    });
    return true;
}

void link_step(Cpu* c, uint32_t link, bool before) {
    if (before && link >= 0x10000 && link <= 0xFFFF9000) load_stay_rooms(c);
    if (!g_lift.on || !before || link < 0x10000 || link > 0xFFFF9000) return;
    if (ld32(link + kLinkProc) != kProcFall) {
        const Cpu saved = *c;
        c->f[1].ps0 = c->f[1].ps1 = 5.;
        guest_call(c, GC(0x023F6564), {link, 0});  // daPy_lk_c::procFall_init
        *c = saved;
    }
    st32(link + kLinkGroundFlags, ld32(link + kLinkGroundFlags) & ~0xE0u);
    stf32(link + kLinkSpeedY, kLiftSpeed);
    st32(link + kLinkFallHeight, ld32(link + kLinkPosY));  // no fall damage from the top
    ++g_lift.steps;
}

}  // namespace mod_stages

using namespace mod_stages;

// JAIZelBasic::spotNameToId(self, name) -> the stage's spot id (1..120), 0 for an unknown stage. A mod stage
// answers as its music_like stage, unless that stage's scene reads a dungeon's save bits.
extern "C" void hook_020277AC(Cpu* c) {
    const uint32_t name_ea = c->r[4];
    f_020277AC_orig(c);
    if (g_stages.empty() || c->r[3] != 0) return;
    const std::string name = guest_text(name_ea, 8);
    for (auto& b : g_stages) {
        if (b.info.name != name) continue;
        if (b.music_id < 0) {
            b.music_id = 0;
            for (uint32_t i = 0; i < kSpots && !b.music_like.empty(); i++)
                if (guest_text(ld32(kSpotNames + i * 4), 16) == b.music_like) b.music_id = int(i + 1);
            if (std::find(std::begin(kStoryScenes), std::end(kStoryScenes), uint32_t(b.music_id)) != std::end(kStoryScenes)) {
                LOG("[mod-stages] %s: music_like %s follows a dungeon's state; the stage has no music", b.info.id.c_str(), b.music_like.c_str());
                b.music_id = 0;
            } else if (!b.music_like.empty() && !b.music_id) {
                LOG("[mod-stages] %s: music_like %s has no music of its own", b.info.id.c_str(), b.music_like.c_str());
            }
            LOG("[mod-stages] %s (%s): music and scene sounds of %s (spot %d)", b.info.id.c_str(), name.c_str(),
                b.music_like.empty() ? "nothing" : b.music_like.c_str(), b.music_id);
        }
        c->r[3] = uint32_t(b.music_id);
        return;
    }
}

// dComIfGs_setGameStartStage: where the save file continues. In a mod stage: the stage's entrance (a place of
// the game, so the file loads without the package), and the mod save area keeps where in the stage the save
// was made. Anywhere else: the game's own choice, and no record of a mod stage.
extern "C" void hook_025217F8(Cpu* c) {
    const std::string stage = current_stage();
    const Built* b = g_stages.empty() ? nullptr : by_name(stage);
    if (!b) {
        f_025217F8_orig(c);
        if (story_store::ready()) {
            auto book = story_store::book();
            clear_resume(book);
        }
        return;
    }
    const uint32_t save = ld32(kSavePtr);
    if (save) {
        char text[8] = {};
        memcpy(text, b->info.entrance.stage.data(), std::min<size_t>(b->info.entrance.stage.size(), 7));
        for (int i = 0; i < 8; i++) st8(save + kReturnPlace + i, uint8_t(text[i]));
        st8(save + kReturnPlace + 8, uint8_t(b->info.entrance.room));
        st8(save + kReturnPlace + 9, uint8_t(b->info.entrance.point));
    }
    // where Link came into the stage: a spawn of it, else the stage's first
    unsigned room = ld8(start_stage() + 10) & 0x3F, point = ld16(start_stage() + 8);
    const bool spawn = std::any_of(b->info.spawns.begin(), b->info.spawns.end(), [&](const Info::SpawnPoint& s) { return s.room == room && s.point == point; });
    if (!spawn) room = b->info.spawns.front().room, point = b->info.spawns.front().point;
    if (story_store::ready()) {
        auto book = story_store::book();
        clear_resume(book);
        const bool kept = book.set(story_mail::kRecordStageResume, b->key, uint8_t(room)) && book.set(story_mail::kRecordStageResumePoint, b->key, uint8_t(point));
        // the game sets it again on many frames (a Game Over's menus): said when it changes
        static std::string said;
        const std::string line = stage + "/" + std::to_string(room) + "/" + std::to_string(point) + (kept ? "" : "/full");
        if (said != line) {
            said = line;
            LOG("[mod-stages] return place in %s (%s): the save file continues at %s room %u point %u; the mod save area %s room %u point %u", b->info.id.c_str(),
                stage.c_str(), b->info.entrance.stage.c_str(), b->info.entrance.room, b->info.entrance.point, kept ? "continues in the stage at" : "is full; not kept:", room,
                point);
        }
    } else {
        LOG("[mod-stages] return place in %s (%s): the save file continues at %s room %u point %u", b->info.id.c_str(), stage.c_str(), b->info.entrance.stage.c_str(),
            b->info.entrance.room, b->info.entrance.point);
    }
}

// dComIfGs_gameStart: a loaded Quest Log starts at the save's return place. When the mod save area says it was
// saved in a mod stage that is installed, it continues there.
extern "C" void hook_02522198(Cpu* c) {
    f_02522198_orig(c);
    if (!story_store::ready()) return;
    auto book = story_store::book();
    for (unsigned r = 0; r < story_block::kAreaRecords; ++r) {
        if (book.record_kind(r) != story_mail::kRecordStageResume) continue;
        const uint16_t key = book.record_key(r);
        const unsigned room = book.record_value(r), point = book.get(story_mail::kRecordStageResumePoint, key);
        for (const auto& b : g_stages) {
            if (b.key != key) continue;
            const bool spawn = std::any_of(b.info.spawns.begin(), b.info.spawns.end(), [&](const Info::SpawnPoint& s) { return s.room == room && s.point == point; });
            if (!spawn) break;
            write_next_stage(b.info.name, room, point);
            static std::string logged;  // the game asks again on following frames while the stage loads
            const std::string line = b.info.name + "/" + std::to_string(room) + "/" + std::to_string(point);
            if (logged == line) return;
            logged = line;
            // a loaded Quest Log saved there, or the game's own restart (Continue after a Game Over)
            LOG("[mod-stages] the return place is in %s/%s: Link continues there (%s room %u point %u)", b.info.mod.c_str(), b.info.id.c_str(), b.info.name.c_str(),
                room, point);
            return;
        }
        LOG("[mod-stages] the Quest Log was saved in a mod stage that is not installed: it continues at the stage's entrance");
        return;
    }
}

// JUTAssertion (file, line, message): logged with the stage while a mod stage is loaded
extern "C" void hook_0273AA24(Cpu* c) {
    if (!g_stages.empty()) {
        const std::string stage = current_stage();
        if (by_name(stage))
            LOG("[mod-stages] game assertion in %s: %s:%u %s", stage.c_str(), guest_text(c->r[3], 96).c_str(), c->r[4], guest_text(c->r[5], 96).c_str());
    }
    f_0273AA24_orig(c);
}

// ---- moving platforms: the rest at each stop -------------------------------------------------------------------
// daBg_c::draw: a room's BG models enter the BG draw lists 0, 1, 2, 3, and each list draws its translucent packets in the
// reverse of their entry (the J3D HD buffers put a packet at the head of its depth slot, 027F0C14 / 027F0DA8; a room's
// models share one slot, all at the room's origin): model 0's are drawn last, on top. So the translucent materials of a
// mod stage room's models 2 and 3 (a light layer on the water, "with_water", or another kit model's glows) were drawn
// before model 1's, the kit's water, and the water covered them. Nintendo met the same in HD: in Omori daBg_c::draw
// enters model 3 before model 1 (0, 3, 2, 1; each model keeps its own lists, lighting and TEV type). A mod stage room
// with model 1 and a model 2 or 3 takes that order: for the call, the stage name daBg_c::draw compares with "Omori"
// (its own 8-byte literal at 10008864, read by nothing else) is the current stage's.
extern "C" void hook_02079D08(Cpu* c) {
    const uint32_t actor = c->r[3];
    constexpr uint32_t kModels = 0x3B4, kModelStride = 0x14;  // daBg_c::bg[4] {J3DModel*, ...}
    bool order = false;
    if (!g_stages.empty() && actor >= mem::kMem2Start && actor < mem::kMem2End - (kModels + 4 * kModelStride)) {
        const std::string stage = current_stage();
        const uint32_t m1 = ld32(actor + kModels + 1 * kModelStride), m2 = ld32(actor + kModels + 2 * kModelStride),
                       m3 = ld32(actor + kModels + 3 * kModelStride);
        order = stage.size() == 7 && m1 && (m2 || m3) && by_name(stage);
    }
    static const bool off = [] {  // test aid WWHD_MOD_STAGE_BG_ORDER=0: the game's order 0, 1, 2, 3 (before/after captures)
        const char* e = std::getenv("WWHD_MOD_STAGE_BG_ORDER");
        return e && *e == '0';
    }();
    if (!order || off) return f_02079D08_orig(c);
    uint8_t saved[8], name[8] = {};
    const uint32_t lit = GD(0x10008864);  // daBg_c::draw's stageOmori ("Omori", 8 bytes)
    for (unsigned k = 0; k < 8; ++k) saved[k] = ld8(lit + k);
    const std::string stage = current_stage();
    for (unsigned k = 0; k < 7; ++k) name[k] = uint8_t(stage[k]);
    for (unsigned k = 0; k < 8; ++k) st8(lit + k, name[k]);
    static bool said = false;
    if (!said) said = true, LOG("[mod-stages] %s: rooms with a model 2 or 3 draw them over model 1 (the water), as Omori does", stage.c_str());
    f_02079D08_orig(c);
    for (unsigned k = 0; k < 8; ++k) st8(lit + k, saved[k]);
}

// daHmlif_c::lift_normal_move (d_a_hmlif.cpp; this = r3): its step state (+0x5A0: 0 on to the next point, 1 speeding up,
// 2 cruising, 3 slowing within 50 units of the point), the point it goes to (+0x560, s8) of its room path (+0x564,
// dPath: points at +8, 16 bytes each), that point's position (+0x568), its speed (speedF +0x370) and position
// (current.pos +0x314). The game turns to the next point when it has slowed to a third of its speed, before it is on the
// point, and never waits. A mod stage's platform with a rest (dwell_s: the point's fourth argument byte, tenths of a
// second, mod_stages_moving.h) instead goes on to the point at that slow speed and stands there for the rest, then the
// game's own move takes it on from a standstill. The rest's state is in the actor's padding (GC m449, cleared on
// creation): +0x561 the phase (0 the game's move, 1 coming to rest, 2 resting), +0x562 the frames left (u16).
namespace {
constexpr uint32_t kLiftPos = 0x314, kLiftSpeedF = 0x370, kLiftPoint = 0x560, kLiftPath = 0x564, kLiftTarget = 0x568, kLiftState = 0x5A0;
constexpr uint32_t kLiftDwellPhase = 0x561, kLiftDwellLeft = 0x562;
uint8_t lift_point_rest(uint32_t self) {
    const uint32_t path = ld32(self + kLiftPath);
    if (path < mem::kMem2Start || path >= mem::kMem2End) return 0;
    const int point = int8_t(ld8(self + kLiftPoint));
    const uint32_t points = ld32(path + 8);
    if (point < 0 || point >= int(ld16(path)) || points < mem::kMem2Start || points >= mem::kMem2End) return 0;
    return ld8(points + uint32_t(point) * 16 + 3);
}
}  // namespace

extern "C" void hook_02175C34(Cpu* c) {
    const uint32_t self = c->r[3];
    const uint8_t phase = ld8(self + kLiftDwellPhase);
    if (phase == 0) {
        const uint8_t before = ld8(self + kLiftState);
        f_02175C34_orig(c);
        // the game has slowed for its point and would turn to the next one: with a rest, on to the point first
        if (before == 3 && ld8(self + kLiftState) == 0 && !g_stages.empty() && lift_point_rest(self) && by_name(current_stage()))
            st8(self + kLiftDwellPhase, 1);
        return;
    }
#if WWHD_DECOMP
    const float dt = wwhd_t60_dt;  // a converted actor's step (true 60 Hz logic): part of a 30 Hz frame
    const bool frame_ends = wwhd_t60_tick30 != 0;
#else
    const float dt = 1.f;
    const bool frame_ends = true;
#endif
    if (phase == 1) {
        float pos[3], target[3];
        for (int k = 0; k < 3; ++k) pos[k] = ldf32(self + kLiftPos + 4 * k), target[k] = ldf32(self + kLiftTarget + 4 * k);
        const bool there = platform_arrive(pos, target, ldf32(self + kLiftSpeedF) * dt);
        for (int k = 0; k < 3; ++k) stf32(self + kLiftPos + 4 * k, pos[k]);
        if (there) {
            stf32(self + kLiftSpeedF, 0.f);  // the game's move speeds up from a standstill
            st16(self + kLiftDwellLeft, uint16_t(platform_dwell_frames(lift_point_rest(self))));
            st8(self + kLiftDwellPhase, 2);
            static unsigned said = 0;  // the first rests, for a test run's log
            if (said < 12) ++said, LOG("[mod-stages] moving platform %08X: rests at (%.0f, %.0f, %.0f) for %u frames", self, pos[0], pos[1], pos[2], unsigned(ld16(self + kLiftDwellLeft)));
        }
        return;
    }
    uint16_t left = ld16(self + kLiftDwellLeft);
    if (left && frame_ends) st16(self + kLiftDwellLeft, --left);
    if (left) return;
    st8(self + kLiftDwellPhase, 0);
    static unsigned said = 0;
    if (said < 12) ++said, LOG("[mod-stages] moving platform %08X: moves on from (%.0f, %.0f, %.0f)", self, ldf32(self + kLiftPos), ldf32(self + kLiftPos + 4), ldf32(self + kLiftPos + 8));
    f_02175C34_orig(c);  // state 0: on to the next point
}

// ---- the stage record ---------------------------------------------------------------------------------------
// A stage's save record (dSv_memBit_c, 0x24 bytes: chests, switches, items, visited rooms, keys, dungeon items)
// lives in dSv_info_c's working copy (+0x778) while the stage is loaded; the game copies it from and back to the
// save's table of 16 (getSave, putSave). A mod stage's is its save group's own, kept in the mod save area
// (story_store; without one, for this session only), and the save file's slot 15 is never written.
namespace {
constexpr uint32_t kWorkingRecord = 0x778, kRecordBytes = 0x24;
std::map<uint16_t, std::array<uint8_t, kRecordBytes>> g_session_records;  // without a mod save area
const Built* g_loaded_record = nullptr;  // the mod stage whose record is in the working copy

// the stage being set up: the start stage once the game has taken the next stage over, else the next stage
const Built* loading_stage() {
    if (const Built* b = by_name(current_stage())) return b;
    return by_name(guest_text(next_stage(), 8));
}
unsigned group_slot(story_mail::Book& book, uint16_t group, bool make) {
    if (const uint8_t slot = book.get(story_mail::kRecordStageGroup, group)) return slot;
    if (!make) return 0;
    std::set<uint8_t> used;
    for (unsigned r = 0; r < story_block::kAreaRecords; ++r)
        if (book.record_kind(r) == story_mail::kRecordStageGroup) used.insert(book.record_value(r));
    for (unsigned slot = 1; slot <= 250; ++slot)
        if (!used.count(uint8_t(slot))) return book.set(story_mail::kRecordStageGroup, group, uint8_t(slot)) ? slot : 0;
    return 0;
}
std::array<uint8_t, kRecordBytes> read_record(const Built& b) {
    std::array<uint8_t, kRecordBytes> out{};
    if (!story_store::ready()) {
        auto it = g_session_records.find(b.group_key);
        if (it != g_session_records.end()) out = it->second;
        return out;
    }
    auto book = story_store::book();
    const unsigned slot = group_slot(book, b.group_key, false);
    if (slot)
        for (unsigned i = 0; i < kRecordBytes; ++i) out[i] = book.get(story_mail::kRecordStageMemory, uint16_t(slot << 8 | i));
    return out;
}
bool write_record(const Built& b, const std::array<uint8_t, kRecordBytes>& bytes) {
    if (!story_store::ready()) {
        g_session_records[b.group_key] = bytes;
        return true;
    }
    auto book = story_store::book();
    const bool any = std::any_of(bytes.begin(), bytes.end(), [](uint8_t v) { return v != 0; });
    const unsigned slot = group_slot(book, b.group_key, any);
    if (!slot) return !any;
    bool ok = true;
    for (unsigned i = 0; i < kRecordBytes; ++i) {
        const uint16_t key = uint16_t(slot << 8 | i);
        if (bytes[i]) ok &= book.set(story_mail::kRecordStageMemory, key, bytes[i]);
        else book.erase(story_mail::kRecordStageMemory, key);
    }
    return ok;
}
}  // namespace

namespace mod_stages {
bool chest_open(unsigned flag) {
    const uint32_t save = ld32(kSavePtr);
    if (!save || flag > 31 || !by_name(current_stage())) return false;
    return (ld32(save + 0x20 + kWorkingRecord) >> flag) & 1u;  // dSv_memBit_c's chests (u32, bit = flag)
}
bool current(std::string& mod, std::string& id) {
    const Built* b = by_name(current_stage());
    if (!b) return false;
    mod = b->info.mod, id = b->info.id;
    return true;
}
// the manifest's actor of the mod stage Link is in that the game's actor at `actor` is (by its home room and place)
const RoomActor* placed_of(uint32_t actor, const Built*& b) {
    b = by_name(current_stage());
    if (!b || actor < mem::kMem2Start || actor + 0x3AC > mem::kMem2End) return nullptr;
    // fopAc_ac_c::home (runtime/guest/include/wwhd/actor.h): pos (3 f32) at 0x2EC, roomNo (s8) at 0x2EC + 0x12
    const int8_t room = int8_t(ld8(actor + 0x2EC + 0x12));
    const float x = ldf32(actor + 0x2EC), y = ldf32(actor + 0x2F0), z = ldf32(actor + 0x2F4);
    if (room < 0 || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return nullptr;
    return placed_actor(b->stage, unsigned(room), x, y, z);
}
bool actor_tag(uint32_t actor, ActorTag& out) {
    out = ActorTag{};
    const Built* b = nullptr;
    const RoomActor* a = placed_of(actor, b);
    if (!a) return false;
    const int8_t room = int8_t(ld8(actor + 0x2EC + 0x12));
    out.mod = b->info.mod, out.stage = b->info.id, out.id = a->id, out.kind = a->actor;
    out.variant = variant_tag(a->actor, a->variant);
    out.room = unsigned(room);
    out.appears_on_switch = a->puzzle.appears_on.given() ? a->puzzle.appears_on.value : 0xFF;
    out.wakes_on_switch = a->puzzle.wakes_on.given() ? a->puzzle.wakes_on.value : 0xFF;
    out.leash_m = a->puzzle.leash;
    return true;
}
// d_a_bk: daBk_Execute, l_bkHIO's mNoticeDist (the patrol's notice distance, 1000) and the actor's sight byte
// (mSightRangePrm, from its params' byte 1)
const uint32_t kBkExecute = GC(0x0209BD1C), kBkNoticeDistance = GD(0x10462368 + 0x24);
constexpr uint32_t kBkSightByte = 0x3D1;
constexpr uint32_t kBkPlayerDistance = 0x434, kBkAction = 0x49C + 6;  // mPlayerDistance, dr.mAction (0 jyunkai, 3 path_run, 4 fight_run)
PatrolSight::PatrolSight(uint32_t proc, uint32_t execute_fn) {
    if (execute_fn != kBkExecute) return;
    const Built* b = nullptr;
    const RoomActor* a = placed_of(proc, b);
    if (!a || a->actor != "bokoblin" || a->puzzle.path.empty()) return;
    // WWHD_PATROL_TRACE: the distance a mod stage's patrol notices Link at (with "sight_m" or the game's 10 m)
    static const bool trace = std::getenv("WWHD_PATROL_TRACE") != nullptr;
    if (trace) proc_ = proc, action_ = int16_t(ld16(proc + kBkAction)), id_ = a->id;
    const float distance = patrol_sight(*a) ? sight_distance(ld8(proc + kBkSightByte)) : 0.f;
    if (distance <= 0) return;
    saved_ = ld32(kBkNoticeDistance), active_ = true;
    stf32(kBkNoticeDistance, distance);
}
PatrolSight::~PatrolSight() {
    if (proc_ && (action_ == 0 || action_ == 3) && int16_t(ld16(proc_ + kBkAction)) == 4)
        LOG("[mod-stages] patrol %s notices Link %.0f units away (its notice distance %.0f)", id_.c_str(), ldf32(proc_ + kBkPlayerDistance),
            ldf32(kBkNoticeDistance));
    if (active_) st32(kBkNoticeDistance, saved_);
}
void rewrite_next_stage(const std::string& name, unsigned room, unsigned point) { write_next_stage(name, room, point); }
// d_a_obj_search: its execute (the method table's entry), and the stage its catch sends Link to (modeFind, when the
// catch event ends: dComIfGp_setNextStage("majroom", 0, 0, -1, ...), the fortress's jail)
const uint32_t kSearchExecute = GC(0x0238DB44);
constexpr const char* kSearchJail = "majroom";
SearchCatch::SearchCatch(uint32_t proc, uint32_t execute_fn) {
    if (execute_fn != kSearchExecute) return;
    const Built* b = nullptr;
    const RoomActor* a = placed_of(proc, b);
    if (!a || a->actor != "searchlight" || !a->puzzle.caught) return;
    if (a->caught.own) {  // one of the package's stages: its name in the game
        const std::string want = a->caught.stage.empty() ? b->info.id : a->caught.stage;
        const Built* to = nullptr;
        for (const auto& o : g_stages)
            if (o.info.mod == b->info.mod && o.info.id == want) to = &o;
        if (!to) return;
        stage_ = to->info.name;
    } else
        stage_ = a->caught.stage;
    room_ = a->caught.room, point_ = a->caught.point, id_ = a->id;
    // only a request this execute makes (one already there is someone else's)
    active_ = !(ld8(next_stage() + 12) && guest_text(next_stage(), 8) == kSearchJail);
}
SearchCatch::~SearchCatch() {
    if (!active_ || !ld8(next_stage() + 12) || guest_text(next_stage(), 8) != kSearchJail) return;
    write_next_stage(stage_, room_, point_);  // the layer, the wipe and the request stay the game's
    LOG("[mod-stages] searchlight %s caught Link: he goes to %s room %u point %u (not the fortress's jail)", id_.c_str(), stage_.c_str(), room_, point_);
}
// The stage's chests with a "then" (opened) and its darknuts with one (their defeat switch set): a change of the
// working record while Link is in the stage runs the actions. The record the game takes on entering (or from
// a save state) is where watching starts, never a change.
void watch_stage_events() {
    static unsigned generation = ~0u;
    static const Built* stage = nullptr;
    static uint32_t chests = 0;
    static std::array<uint32_t, 4> switches{};
    const Built* b = by_name(current_stage());
    const uint32_t save = ld32(kSavePtr);
    if (!b || !save || b != g_loaded_record) { stage = nullptr; return; }
    const uint32_t rec = save + 0x20 + kWorkingRecord;
    const uint32_t now_chests = ld32(rec);
    std::array<uint32_t, 4> now_switches{};
    for (unsigned i = 0; i < 4; ++i) now_switches[i] = ld32(rec + 4 + i * 4);  // dSv_memBit_c::mSwitch
    if (b != stage || generation != g_record_generation) {
        stage = b, generation = g_record_generation, chests = now_chests, switches = now_switches;
        return;
    }
    if (now_chests == chests && now_switches == switches) return;
    // the game's log names each switch that changes (by its name in the manifest) and each chest opened: what a
    // puzzle did, for the author
    for (unsigned no = 0; no < 128; ++no) {
        const bool was = (switches[no >> 5] >> (no & 31)) & 1u, is = (now_switches[no >> 5] >> (no & 31)) & 1u;
        if (was == is) continue;
        std::string name;
        for (const auto& [n, v] : b->stage.switches)
            if (v == no) name += (name.empty() ? " (" : ", ") + n;
        LOG("[mod-stages] %s/%s: switch %u%s %s", b->info.mod.c_str(), b->info.id.c_str(), no, name.empty() ? "" : (name + ")").c_str(), is ? "on" : "off");
    }
    for (unsigned f = 0; f < 32; ++f)
        if (((now_chests >> f) & 1u) && !((chests >> f) & 1u)) LOG("[mod-stages] %s/%s: chest %u opened", b->info.mod.c_str(), b->info.id.c_str(), f);
    for (const auto& r : b->stage.rooms)
        for (const auto& a : r.actors) {
            if (a.then.empty()) continue;
            if (a.actor == "chest" && ((now_chests >> a.flag) & 1u) && !((chests >> a.flag) & 1u)) run_then(b->info.mod, a.then, "chest " + a.id + " opened");
            if (a.defeat_switch) {
                const unsigned w = a.defeat_switch >> 5, bit = a.defeat_switch & 31;
                if (((now_switches[w] >> bit) & 1u) && !((switches[w] >> bit) & 1u)) run_then(b->info.mod, a.then, a.actor + " " + a.id + " defeated");
            }
        }
    chests = now_chests, switches = now_switches;
}
// ---- water that moves on a switch (mod_stages_water.h) ---------------------------------------------------------------
// A room's water is the col_water group of its own collision (the room's static dBgW, whose vertex table is the room.dzb's
// own: cBgW::SetVtx) and its BG model 1 (daBg_c). While the room is loaded the port keeps both at the level the switch
// asks for: the water triangles' vertices (only theirs: the builder gives them vertices of their own) and planes, the
// game's cBgW::MakeNodeTree for the bounds, and the model's base matrix. The model's height is where the level is: a
// room that has just loaded (or a save state) is read from it, so a fresh room is put at its level at once.
namespace {
constexpr uint32_t kRoomBgW = 0xC;          // dStage_roomStatus_c::mpBgW (0x228) from mFlags (0x21C)
constexpr uint32_t kBgModels = 0x3B4, kBgModel = 0x14, kBgBgW = 0x404;  // daBg_c::bg[4] {J3DModel*, ...}, daBg_c::bgw
constexpr uint32_t kModelTransY = 0xC8 + 0x1C;  // J3DModel::mBaseTransformMtx [1][3]
// cBgW (c_bg_w.h): mFlags, pm_tri (cBgW_TriElm 0x18: normal, D), pm_vtx_tbl, pm_bgd (cBgD: vertices, triangles (0xA:
// three vertices, info, group), ..., groups (0x34, info at 0x30))
constexpr uint32_t kBgWFlags = 0x6C, kBgWTri = 0x88, kBgWVtx = 0x90, kBgWBgd = 0x94;
constexpr uint32_t kWaterBit = 0x100;  // a group's water bit (stage_builder.py build_dzb)
struct WaterRoom {
    uint32_t bgw = 0, model = 0;
    uint32_t with = 0;                 // model 2: the room's extra materials marked "with_water" (0: none)
    bool bad = false;                  // the room's collision is not one the port can move (said once)
    std::vector<uint32_t> vertices;    // the water's vertex indices
    std::vector<float> built;          // their modelled heights
    std::vector<uint32_t> triangles;   // the water's triangle indices
    float top = 0;                     // the modelled surface (the vertices' highest)
    float plane_sign = -1;             // D = sign * (normal . a), as the game's planes have it
    WaterMotion motion;
    bool was_on = false;
    unsigned wait = 0;
};
std::map<unsigned, WaterRoom> g_water;  // the current stage's loaded rooms with water, by room
const Built* g_water_stage = nullptr;

bool guest_range(uint32_t a, uint32_t bytes) { return a >= mem::kMem2Start && bytes <= mem::kMem2End - mem::kMem2Start && a <= mem::kMem2End - bytes; }
uint32_t stage_record(uint32_t save) { return save + 0x20 + kWorkingRecord; }  // dSv_memBit_c: chests, switches (+4)
bool record_switch(uint32_t save, unsigned no) { return no < 128 && ((ld32(stage_record(save) + 4 + (no >> 5) * 4) >> (no & 31)) & 1u); }
void record_switch_on(uint32_t save, unsigned no) {
    if (no >= 128) return;
    const uint32_t at = stage_record(save) + 4 + (no >> 5) * 4;
    st32(at, ld32(at) | 1u << (no & 31));
}
// the room's static collision and the BG actor that registered it (dBgS's element table: {bgw, flags, id, actor})
bool room_water_parts(unsigned room, uint32_t& bgw, uint32_t& model, uint32_t* with = nullptr) {
    bgw = ld32(GD(0x1047E8E8) + room * kRoomStride + kRoomBgW);
    if (!guest_range(bgw, 0xA8)) return false;
    const uint32_t registry = play() + GI(0x12A0), slot = ld32(bgw);
    if (slot >= 256) return false;
    const uint32_t entry = registry + slot * 20;
    if (!guest_range(entry, 20) || ld32(entry) != bgw || !(ld32(entry + 4) & 1)) return false;
    const uint32_t actor = ld32(entry + 12);
    if (!guest_range(actor, kBgBgW + 4) || ld32(actor + kBgBgW) != bgw) return false;
    model = ld32(actor + kBgModels + kWaterModelSlot * kBgModel);
    if (with) {  // model 2, the "with_water" extra materials' (said missing by the caller when the room has some)
        *with = ld32(actor + kBgModels + kWaterWithSlot * kBgModel);
        if (!guest_range(*with, kModelTransY + 4)) *with = 0;
    }
    return guest_range(model, kModelTransY + 4);
}
// reads the water of a freshly seen room: false (and why) when the collision can't be moved
bool read_water(WaterRoom& w, float offset, std::string& why) {
    const uint32_t bgd = ld32(w.bgw + kBgWBgd), vtx = ld32(w.bgw + kBgWVtx), planes = ld32(w.bgw + kBgWTri);
    if (!guest_range(bgd, 0x28) || (ld8(w.bgw + kBgWFlags) & 1)) return why = "its collision is not the room's own", false;
    const uint32_t nv = ld32(bgd), nt = ld32(bgd + 8), ng = ld32(bgd + 0x20), tris = ld32(bgd + 0xC), groups = ld32(bgd + 0x24);
    if (vtx != ld32(bgd + 4) || nv > 65535 || nt > 65535 || ng > 64 || !guest_range(vtx, nv * 12) || !guest_range(tris, nt * 10) ||
        !guest_range(groups, ng * 0x34) || !guest_range(planes, nt * 0x18))
        return why = "its collision is not one the port knows", false;
    std::vector<uint8_t> is_water(nv, 0), other(nv, 0);
    w.vertices.clear(), w.built.clear(), w.triangles.clear();
    for (uint32_t t = 0; t < nt; ++t) {
        const uint32_t at = tris + t * 10, g = ld16(at + 8);
        const bool water = g < ng && (ld32(groups + g * 0x34 + 0x30) & kWaterBit);
        if (water) w.triangles.push_back(t);
        for (uint32_t k = 0; k < 3; ++k) {
            const uint32_t v = ld16(at + k * 2);
            if (v >= nv) return why = "a triangle names a vertex it hasn't", false;
            (water ? is_water : other)[v] = 1;
        }
    }
    if (w.triangles.empty()) return why = "its collision has no col_water", false;
    for (uint32_t v = 0; v < nv; ++v) {
        if (!is_water[v]) continue;
        if (other[v]) return why = "its water shares vertices with the ground (a stage built before moving water: rebuild it)", false;
        w.vertices.push_back(v);
        w.built.push_back(ldf32(vtx + v * 12 + 4) - offset);
    }
    w.top = *std::max_element(w.built.begin(), w.built.end());
    // the planes' sign (cM3d_CalcPla): D of the first triangle against its first vertex
    const uint32_t t0 = tris + w.triangles[0] * 10, a = vtx + ld16(t0) * 12, p = planes + w.triangles[0] * 0x18;
    const float dot = ldf32(p) * ldf32(a) + ldf32(p + 4) * ldf32(a + 4) + ldf32(p + 8) * ldf32(a + 8);
    w.plane_sign = std::fabs(ldf32(p + 12) - dot) < std::fabs(ldf32(p + 12) + dot) ? 1.f : -1.f;
    return true;
}
// puts the water at `offset` from its modelled height: its vertices and planes, the bounds (the game's own
// cBgW::MakeNodeTree, as a moving BG's Move ends) and the water model
void place_water(Cpu* c, WaterRoom& w, float offset) {
    const uint32_t vtx = ld32(w.bgw + kBgWVtx), planes = ld32(w.bgw + kBgWTri), tris = ld32(ld32(w.bgw + kBgWBgd) + 0xC);
    for (size_t i = 0; i < w.vertices.size(); ++i) stf32(vtx + w.vertices[i] * 12 + 4, w.built[i] + offset);
    for (uint32_t t : w.triangles) {
        const uint32_t a = vtx + ld16(tris + t * 10) * 12, p = planes + t * 0x18;
        stf32(p + 12, w.plane_sign * (ldf32(p) * ldf32(a) + ldf32(p + 4) * ldf32(a + 4) + ldf32(p + 8) * ldf32(a + 8)));
    }
    const Cpu saved = *c;
    guest_call(c, GC(0x02009B38), {w.bgw});  // cBgW::MakeNodeTree
    *c = saved;
    stf32(w.model + kModelTransY, offset);
    if (w.with) stf32(w.with + kModelTransY, offset);  // the light layer on the water (with_water) goes with it
}
}  // namespace

void water_tick(Cpu* c) {
    // one step per 30 Hz frame: with true 60 Hz logic (decomp build) the rooms' BG and the event tag run on the step that
    // ends the frame, and so does the water
#if WWHD_DECOMP
    if (!wwhd_t60_tick30) return;
#endif
    const Built* b = by_name(current_stage());
    const uint32_t save = ld32(kSavePtr);
    if (!b || !save || b != g_loaded_record) {
        g_water.clear(), g_water_stage = nullptr;
        return;
    }
    if (b != g_water_stage) g_water.clear(), g_water_stage = b;
    for (const auto& r : b->stage.rooms) {
        const WaterFields& f = r.water;
        if (!f.given) continue;
        uint32_t bgw = 0, model = 0, with = 0;
        const bool carries = std::any_of(r.extra_materials.begin(), r.extra_materials.end(), [](const auto& x) { return x.second.with_water; });
        const uint8_t flags = room_flags(int(r.room));
        if (!(flags & 1) || (flags & 6) || !room_water_parts(r.room, bgw, model, carries ? &with : nullptr)) {
            g_water.erase(r.room);
            continue;
        }
        WaterRoom& w = g_water[r.room];
        const bool on = record_switch(save, f.sw.value);
        const float now = ldf32(model + kModelTransY);
        if (w.bgw != bgw || w.model != model || w.with != with || (!w.bad && std::fabs(now - float(w.motion.offset)) > 0.01f)) {
            // a room just loaded (or a save state): read its water and put it where the switch says, at once
            w = WaterRoom{};
            w.bgw = bgw, w.model = model, w.with = with;
            if (carries && !with) LOG("[mod-stages] %s room %u: its with_water materials have no model 2 (a stage built before with_water: rebuild it)", b->info.id.c_str(), r.room);
            std::string why;
            if (!std::isfinite(now) || !read_water(w, now, why)) {
                w.bad = true;
                LOG("[mod-stages] %s room %u: the water can't move: %s", b->info.id.c_str(), r.room, why.c_str());
                continue;
            }
            w.was_on = on;
            w.motion.offset = on ? f.level - w.top : 0;
            place_water(c, w, float(w.motion.offset));
            // a shot that never played (the switch turned on by hand, or Link far away) doesn't play later
            if (on && f.has_camera) record_switch_on(save, f.shown_switch);
            LOG("[mod-stages] %s room %u: water at %.0f (modelled %.0f; switch %u %s; %zu triangles)", b->info.id.c_str(), r.room, w.top + w.motion.offset, w.top,
                f.sw.value, on ? "on" : "off", w.triangles.size());
            continue;
        }
        if (w.bad) continue;
        const double target = on ? f.level - w.top : 0;
        if (on != w.was_on) {
            w.was_on = on;
            w.wait = on && f.has_camera ? kWaterCameraWait : 0;  // the camera gets there first
            LOG("[mod-stages] %s room %u: switch %u %s: the water %s to %.0f", b->info.id.c_str(), r.room, f.sw.value, on ? "on" : "off",
                target < w.motion.offset ? "drains" : "rises", target + w.top);
        }
        if (w.wait) {
            --w.wait;
            continue;
        }
        if (w.motion.offset == target && w.motion.velocity == 0) continue;
        const bool moving = water_step(w.motion, target, f.speed);
        place_water(c, w, float(w.motion.offset));
        if (moving && f.sound) {
            const Cpu saved = *c;
            guest_call(c, GC(0x025E1988), {w.motion.velocity < 0 ? kWaterSoundDown : kWaterSoundUp});  // mDoAud_seStartSystem, as daObjTide each frame
            *c = saved;
        }
        if (!moving) {
            if (on && f.has_camera) record_switch_on(save, f.shown_switch);
            LOG("[mod-stages] %s room %u: the water is at %.0f", b->info.id.c_str(), r.room, w.top + w.motion.offset);
        }
    }
}

// A crystal switch's camera shot (mod_stages_puzzle.h) plays once per save. The crystal's own type plays it at every
// strike; here its shot is marked as shown when the event runs, and a crystal whose shot has been shown gets the plain
// type (its parameter word: the builder's has the shot's type). Nothing is kept on this side: the crystal's state, its
// parameters and the switch are all the game's, so a save state taken in the middle of a shot goes on from there.
void crystal_tick() {
    const Built* b = by_name(current_stage());
    const uint32_t save = ld32(kSavePtr);
    if (!b || !save || b != g_loaded_record) return;
    const auto has_shot = [](const RoomActor& a) { return a.puzzle.camera.given; };
    if (std::none_of(b->stage.rooms.begin(), b->stage.rooms.end(), [&](const Room& r) { return std::any_of(r.actors.begin(), r.actors.end(), has_shot); })) return;
    constexpr uint32_t kParams = 0xB0, kSubMethod = 0xF0, kHome = 0x2EC, kHomeRoom = kHome + 0x12, kState = 0x749;  // fopAc_ac_c, daSwhit0_c::mState
    const uint32_t execute = GC(0x024A1E20);  // daSwhit0_Execute
    uint32_t n = ld32(GD(0x101F3328));        // g_fopAcTg_Queue
    for (int k = 0; k < 4096 && guest_range(n, 0x14); ++k, n = ld32(n + 8)) {
        const uint32_t actor = ld32(n + 0xC);
        if (!guest_range(actor, 0x758)) continue;
        const uint32_t methods = ld32(actor + kSubMethod);
        if (methods < mem::kMem2Start || methods >= mem::kMem2End || ld32(methods + 8) != execute) continue;
        const int8_t room = int8_t(ld8(actor + kHomeRoom));
        if (room < 0 || size_t(room) >= b->stage.rooms.size()) continue;
        const auto& actors = b->stage.rooms[size_t(room)].actors;
        const double x = ldf32(actor + kHome), y = ldf32(actor + kHome + 4), z = ldf32(actor + kHome + 8);
        const auto a = std::find_if(actors.begin(), actors.end(), [&](const RoomActor& o) {
            return has_shot(o) && std::hypot(o.position.x - x, o.position.y - y, o.position.z - z) < 2;
        });
        if (a == actors.end()) continue;
        bool shown = record_switch(save, a->puzzle.shown_switch);
        if (!shown && ld8(actor + kState) == kCrystalDemo) {
            record_switch_on(save, a->puzzle.shown_switch);
            shown = true;
            LOG("[mod-stages] %s room %d: crystal %s struck: its camera shot", b->info.id.c_str(), int(room), a->id.c_str());
        }
        const uint32_t params = ld32(actor + kParams), want = crystal_type(params, shown);
        if (params != want) st32(actor + kParams, want);
    }
}

// The enemies' groups (mod_stages_puzzle.h): a mod stage's ALLdie with the port's group marker counts only its group's
// enemies. The game's actor stays: its switch, its action (0x3AC) and its timer (0x3AE) are the game's, with the game's
// rule (daAlldie_c::actionCheck / actionTimer: no enemy left, then 65 steps without one, then its switch); the port
// holds the game's own step at ACT_WAIT (which does nothing) and runs the rule here with the group's enemies instead
// of fopAcM_myRoomSearchEnemy's whole room. Its group: an enemies_dead_switch's "group", or, for an ALLdie kAlldieLift
// above an enemy (a one-enemy group: the enemy's "sets") or an earth shutter ("opens_when_enemies_dead": a group), that
// enemy alone or the shutter's group. An enemy counts while the game has it (as fopAcM_myRoomSearchEnemy's).
void group_tick() {
    const Built* b = by_name(current_stage());
    const uint32_t save = ld32(kSavePtr);
    if (!b || !save || b != g_loaded_record) return;
    constexpr uint32_t kParams = 0xB0, kSubMethod = 0xF0, kHome = 0x2EC, kHomeRoom = kHome + 0x12, kGroup = 0x2DA;
    constexpr uint32_t kAction = 0x3AC, kState = 0x3AD, kTimer = 0x3AE;  // daAlldie_c::mAction, _3AD (the port's), mTimer
    constexpr uint8_t kActWait = 0, kCheck = 0, kTiming = 1, kDone = 2;   // ACT_WAIT; the port's own steps in _3AD
    constexpr int16_t kSteps = 65;                                         // the game's timer
    const uint32_t execute = GC(0x0204854C);                               // daAlldie_Execute
    struct Watch {
        uint32_t actor;
        const RoomActor* owner;
    };
    std::vector<Watch> watches;
    std::vector<std::pair<uint32_t, const RoomActor*>> enemies;  // the game's enemies of this stage: actor, its manifest entry
    uint32_t n = ld32(GD(0x101F3328));                           // g_fopAcTg_Queue
    for (int k = 0; k < 4096 && guest_range(n, 0x14); ++k, n = ld32(n + 8)) {
        const uint32_t actor = ld32(n + 0xC);
        if (!guest_range(actor, 0x3B0)) continue;
        const int8_t room = int8_t(ld8(actor + kHomeRoom));
        if (room < 0 || size_t(room) >= b->stage.rooms.size()) continue;
        const double x = ldf32(actor + kHome), y = ldf32(actor + kHome + 4), z = ldf32(actor + kHome + 8);
        if (ld8(actor + kGroup) == 2) {
            if (const RoomActor* a = placed_actor(b->stage, unsigned(room), x, y, z)) enemies.push_back({actor, a});
            continue;
        }
        const uint32_t methods = ld32(actor + kSubMethod);
        if (methods < mem::kMem2Start || methods >= mem::kMem2End || ld32(methods + 8) != execute) continue;
        if (((ld32(actor + kParams) >> 16) & 0xFF) != kGroupMarker) continue;
        const RoomActor* owner = placed_actor(b->stage, unsigned(room), x, y, z);
        if (!owner || owner->actor != "enemies_dead_switch") owner = placed_actor(b->stage, unsigned(room), x, y - kAlldieLift, z);
        if (owner) watches.push_back({actor, owner});
    }
    for (const auto& w : watches) {
        const uint32_t a = w.actor;
        st8(a + kAction, kActWait);  // the game's step does nothing; its rule runs here
        const unsigned sw = (ld32(a + kParams) >> 8) & 0xFF;
        if (ld8(a + kState) == kDone || record_switch(save, sw)) {
            st8(a + kState, kDone);
            continue;
        }
        const RoomActor* o = w.owner;
        const std::string group = gate_kind(o->actor) ? o->gate.group : o->actor == "enemies_dead_switch" ? o->puzzle.group : std::string();
        const bool alive = std::any_of(enemies.begin(), enemies.end(), [&](const auto& e) { return group.empty() ? e.second == o : e.second->puzzle.group == group; });
        const uint8_t state = ld8(a + kState);
        static const bool trace = std::getenv("WWHD_GROUP_TRACE") != nullptr;  // each watch's owner, state and enemies, twice a second
        static unsigned ticks = 0;
        if (trace && (++ticks % 15) == 0)
            LOG("[mod-stages] group trace: ALLdie %08X switch %u owner %s %s group '%s' state %u timer %d alive %d (%zu enemies of the stage)", a, sw,
                o->actor.c_str(), o->id.c_str(), group.c_str(), unsigned(state), int(int16_t(ld16(a + kTimer))), int(alive), enemies.size());
        if (alive) {
            if (state != kCheck) st8(a + kState, kCheck);
        } else if (state == kCheck) {
            st8(a + kState, kTiming);
            st16(a + kTimer, uint16_t(kSteps));
        } else if (int16_t(ld16(a + kTimer)) > 0) {
            st16(a + kTimer, uint16_t(int16_t(ld16(a + kTimer)) - 1));
        } else {
            st8(a + kState, kDone);
            record_switch_on(save, sw);
            LOG("[mod-stages] %s: %s defeated: switch %u on (the game's ALLdie, counting %s)", b->info.id.c_str(),
                group.empty() ? (o->actor + " " + o->id).c_str() : ("group " + group).c_str(), sw, group.empty() ? "that enemy" : "the group's enemies");
        }
    }
}

// A camera zone with "stick_follows_camera" (mod_stages_cameras.h): while the camera is the zone's (the entry of the
// room's camera list it read from the ground under Link, dCamera_c::mRoomMapToolCameraIdx), the game's heading hold
// across camera cuts (dCamera_c::mDMCSystem, set by setDMCAngle when a fixed camera starts or its eye moves) is dropped
// each frame, so the stick stays relative to the camera Link sees (d_camera_run.cpp: mAngleY is the camera's yaw again).
void camera_zone_tick() {
    const Built* b = by_name(current_stage());
    if (!b || b != g_loaded_record) return;
    const auto p = ss::link_place();
    if (!p.valid || p.room >= b->stage.rooms.size()) return;
    const auto& zones = b->stage.rooms[p.room].cameras;
    if (std::none_of(zones.begin(), zones.end(), [](const CameraZone& z) { return z.stick_follows_camera; })) return;
    const uint32_t process = ld32(play() + GI(0x5AF8));  // the camera process (dComIfGp_getCamera(0)); its dCamera_c at +0x248
    if (!process) return;
    const uint32_t cam = process + 0x248;
    const CameraZone* z = camera_zone_of_entry(zones, int32_t(ld32(cam + 0x360)));  // mRoomMapToolCameraIdx
    if (z && z->stick_follows_camera) st8(cam + 0x224, 0);                          // mDMCSystem: no heading held
}

// A door (daDoor10_c) with a shutter or big gate before it: its bars' event comes after the gate's (mod_stages_events.h)
bool door_waits_for_gate(Cpu* c, uint32_t proc) {
    if (g_stages.empty()) return false;
    static const uint32_t kDoorExecute = GC(0x021277D0), kShutterExecute = GC(0x02484DC8), kEarthExecute = GC(0x02484F90), kBigExecute = GC(0x0235D2CC);
    constexpr uint32_t kSubMethod = 0xF0, kCommand = 0xF8, kHome = 0x2EC, kFrontCheck = 0x3BC, kBars = 0x4C4 + 8;
    auto execute_of = [](uint32_t a) {
        const uint32_t sub = ld32(a + kSubMethod);
        return sub >= mem::kMem2Start && sub + 12 <= mem::kMem2End ? ld32(sub + 8) : 0;
    };
    if (execute_of(proc) != kDoorExecute || !ld8(proc + kBars) || ld16(proc + kCommand)) return false;
    const Built* b = by_name(current_stage());
    const uint32_t save = ld32(kSavePtr);
    if (!b || !save) return false;
    auto at = [](uint32_t a, const Point& p) {
        return std::fabs(ldf32(a + kHome) - p.x) < 1 && std::fabs(ldf32(a + kHome + 4) - p.y) < 1 && std::fabs(ldf32(a + kHome + 8) - p.z) < 1;
    };
    for (const auto& d : b->stage.doors) {
        if (!at(proc, d.position)) continue;
        const GateBars bars = gate_bars(b->stage, d);
        const bool front = ld8(proc + kFrontCheck) == 0;  // the side Link is on
        const std::string& id = front ? bars.front_gate : bars.back_gate;
        if (id.empty()) return false;
        const unsigned room = front ? d.a : d.b;
        const uint32_t args[3] = {c->r[3], c->r[4], c->r[5]};  // the hooked function's own, still to be called with them
        const bool on = guest_call(c, GC(0x025BA0C0), {save + 0x20, front ? bars.front : bars.back, room}) != 0;  // dSv_info_c::isSwitch
        for (int k = 0; k < 3; ++k) c->r[3 + k] = args[k];
        if (!on) return false;
        const RoomActor* gate = nullptr;
        for (unsigned n : {d.a, d.b})
            if (n < b->stage.rooms.size())
                for (const auto& a : b->stage.rooms[n].actors)
                    if (a.id == id) gate = &a;
        const GateActor kind = gate ? gate_actor(gate->actor, gate->variant) : GateActor::None;
        const uint32_t execute = kind == GateActor::Shutter ? kShutterExecute : kind == GateActor::EarthShutter ? kEarthExecute : kind == GateActor::BigGate ? kBigExecute : 0;
        if (!execute) return false;
        uint32_t n = ld32(GD(0x101F3328));  // g_fopAcTg_Queue
        for (unsigned k = 0; n && k < 4096; ++k, n = ld32(n + 8)) {
            if (n < mem::kMem2Start || n + 0x10 > mem::kMem2End) return false;
            const uint32_t a = ld32(n + 0xC);
            if (a < mem::kMem2Start || a + 0x460 > mem::kMem2End || execute_of(a) != execute || !at(a, gate->position)) continue;
            GateState g;
            g.in_event = ld16(a + kCommand) == 2;
            if (kind == GateActor::Shutter) g.order = int(ld32(a + 0x43C)), g.seen = ld8(a + 0x452) != 0, g.settling = int8_t(ld8(a + 0x453));
            else if (kind == GateActor::EarthShutter) g.order = int(ld32(a + 0x41C)), g.seen = ld8(a + 0x432) != 0;
            else g.phase = ld8(a + 0x3E2);
            if (!gate_opening_pending(kind, g)) return false;
            static uint32_t told = 0;  // the door's process, said once per door
            if (const uint32_t id = ld32(proc + 4); told != id) told = id, LOG("[mod-stages] %s: the bars of the door to rooms %u and %u wait for gate %s", b->info.id.c_str(), d.a, d.b, gate->id.c_str());
            return true;
        }
        return false;  // no such actor now: the door goes on alone
    }
    return false;
}

bool set_switch(const std::string& mod, unsigned no, bool on, std::string& why) {
    const Built* here = by_name(current_stage());
    const uint32_t save = ld32(kSavePtr);
    if (!here || here->info.mod != mod || !save) return why = "Link is not in a stage of " + mod, false;
    if (no > 127) return why = "a stage's switches are 0..127", false;
    const uint32_t at = save + 0x20 + kWorkingRecord + 4 + (no >> 5) * 4;  // dSv_memBit_c::mSwitch
    const uint32_t bit = 1u << (no & 31);
    st32(at, on ? (ld32(at) | bit) : (ld32(at) & ~bit));
    LOG("[mod-stages] %s/%s: switch %u turned %s by the editor", mod.c_str(), here->info.id.c_str(), no, on ? "on" : "off");
    return true;
}
bool scene_switch(const std::string& mod, const std::string& name, int number, bool on, std::string& why) {
    const std::string stage = current_stage();
    const Built* here = by_name(stage);
    if (!here || here->info.mod != mod)
        return why = "Link is not in a stage of " + mod + " (the game's stage is " + stage + (here ? ", " + here->info.mod + "'s" : std::string(", no mod stage")) + ")", false;
    unsigned no = number < 0 ? 0xFFu : unsigned(number);
    if (!name.empty()) {
        const auto found = here->stage.switches.find(name);
        if (found == here->stage.switches.end()) return why = "stage " + here->info.id + " has no switch \"" + name + "\"", false;
        no = found->second;
    }
    if (!set_switch(mod, no, on, why)) return false;
    LOG("[mod-stages] %s/%s: (that was a scene's switch step: %s)", mod.c_str(), here->info.id.c_str(), name.empty() ? std::to_string(no).c_str() : name.c_str());
    return true;
}
bool switch_state(const std::string& mod, const std::string& name, int number, bool& on, std::string& why) {
    const std::string stage = current_stage();
    const Built* here = by_name(stage);
    const uint32_t save = ld32(kSavePtr);
    if (!here || here->info.mod != mod || !save) return why = "Link is not in a stage of " + mod + " (the game's stage is " + stage + ")", false;
    unsigned no = number < 0 ? 0xFFu : unsigned(number);
    if (!name.empty()) {
        const auto found = here->stage.switches.find(name);
        if (found == here->stage.switches.end()) return why = "stage " + here->info.id + " has no switch \"" + name + "\"", false;
        no = found->second;
    }
    if (no > 127) return why = "a stage's switches are 0..127", false;
    on = (ld32(save + 0x20 + kWorkingRecord + 4 + (no >> 5) * 4) >> (no & 31)) & 1;  // dSv_memBit_c::mSwitch, as set_switch
    return true;
}
bool reset_save(const std::string& mod, const std::string& group, std::string& why) {
    const uint16_t key = save_key(mod, "group:" + group);
    g_session_records.erase(key);
    if (story_store::ready()) {
        auto book = story_store::book();
        if (const unsigned slot = group_slot(book, key, false)) {
            for (unsigned i = 0; i < kRecordBytes; ++i) book.erase(story_mail::kRecordStageMemory, uint16_t(slot << 8 | i));
            book.erase(story_mail::kRecordStageGroup, key);
        }
    }
    const Built* here = by_name(current_stage());
    const uint32_t save = ld32(kSavePtr);
    if (here && here->group_key == key && save)
        for (unsigned i = 0; i < kRecordBytes; ++i) st8(save + 0x20 + kWorkingRecord + i, 0);
    LOG("[mod-stages] %s: the save group %s's record is reset", mod.c_str(), group.c_str());
    (void)why;
    return true;
}
}  // namespace mod_stages

// dSv_info_c::getSave(info, stage number): the stage's record into the working copy
extern "C" void hook_025B9C9C(Cpu* c) {
    const uint32_t info = c->r[3], number = c->r[4];
    f_025B9C9C_orig(c);
    if (g_stages.empty() || number != 15) return;
    const Built* b = loading_stage();
    g_loaded_record = b;
    if (!b) return;
    ++g_record_generation;
    const auto bytes = read_record(*b);
    for (unsigned i = 0; i < kRecordBytes; ++i) st8(info + kWorkingRecord + i, bytes[i]);
    LOG("[mod-stages] %s: record of save group %s loaded (chests %02X%02X%02X%02X, keys %u, dungeon items %02X)%s", b->info.id.c_str(), b->stage.save_group.c_str(),
        bytes[0], bytes[1], bytes[2], bytes[3], bytes[0x20], bytes[0x21], story_store::ready() ? "" : " (no mod save area: kept for this session only)");
}

// dSv_info_c::putSave(info, stage number): the working copy back into the stage's record
extern "C" void hook_025B9D24(Cpu* c) {
    const uint32_t info = c->r[3], number = c->r[4];
    const Built* b = g_stages.empty() || number != 15 ? nullptr : by_name(current_stage());
    if (!b || b != g_loaded_record) {
        if (b && g_loaded_record && b->group_key == g_loaded_record->group_key) b = g_loaded_record;
        else if (b) {
            // the working copy isn't this stage's (a save state loaded elsewhere, say): nothing to keep, and the save
            // file's slot 15 stays as it is
            LOG("[mod-stages] %s: the working record is not the stage's; not kept", b->info.id.c_str());
            return;
        } else {
            f_025B9D24_orig(c);
            return;
        }
    }
    std::array<uint8_t, kRecordBytes> bytes{};
    for (unsigned i = 0; i < kRecordBytes; ++i) bytes[i] = ld8(info + kWorkingRecord + i);
    if (!write_record(*b, bytes)) LOG("[mod-stages] %s: the mod save area is full; the stage's record is not kept", b->info.id.c_str());
    else
        LOG("[mod-stages] %s: record of save group %s kept (chests %02X%02X%02X%02X, keys %u, dungeon items %02X)", b->info.id.c_str(), b->stage.save_group.c_str(),
            bytes[0], bytes[1], bytes[2], bytes[3], bytes[0x20], bytes[0x21]);
}

// dSv_danBit_c::init(dan, stage number): the dungeon switches (0x80..0xBF) start fresh when the stage number
// changes; each save group of mod stages counts as a stage number of its own (0x20 and up)
extern "C" void hook_025B9174(Cpu* c) {
    if (!g_stages.empty() && c->r[4] == 15)
        if (const Built* b = loading_stage()) c->r[4] = 0x20 + b->group_index;
    f_025B9174_orig(c);
}

// ---- sized push blocks ----------------------------------------------------------------------------------------
// A push block of a mod stage (the decoration variants with push, mod_stages_decor.h) with "scale" or "width_m" /
// "height_m" is placed in the scaled-actor table (its size in tenths); daObjMovebox scales only its model by the
// actor's scale, while its collision (the background), its ground and wall checks and its push step keep the 150-unit
// cube's. The port sizes the rest by the same factors, for these blocks only (proc Obj_Movebox, a sane scale, Link's
// stage a mod stage): Nintendo's stages and unscaled blocks run the game's code unchanged.
//   - Mthd_Create, its first call: the actor's scale becomes the manifest's exact size (the table's tenths are close);
//   - Mthd_Create and Mthd_Execute: the type's attribute record (M_attr) holds the sized values while the call runs
//     (the box's width and height, the push step; push_scale_attributes) and the game's again after;
//   - set_mtx: the matrix the block returns for its background (and its culling) carries the size;
//   - chk_wall_pre: the wall it may not be pushed into is looked for one of its own push steps ahead (the game's 74
//     units for a 75-unit step); and a floor switch's plate is no wall for any push block of a mod stage.
//   - Link's changeFrontWallTypeProc: a block lower than 75 cm waits the game's grab delay before he hops onto it;
//   - the floor switch's ride callback: any push block on a heavy plate weighs it down (the game: Link in Iron Boots only).
namespace mod_stages {
namespace {
constexpr uint16_t kMoveboxProc = 0x2B;  // Obj_Movebox (dStage_objectNameInf)
constexpr uint16_t kSwpushProc = 0x1B;   // Obj_Swpush: the floor switch Kbota_A
constexpr uint32_t kMoveboxBytes = 0x7D8, kMoveboxTypes = 13, kMoveboxMtx = 0x3E8, kMoveboxGrid = 0x740, kBgcWallPos = 0x64;
constexpr uint32_t kWallWorkBytes = 0x6C, kWallPolyActor = 0x14 + 8;  // dBgS_ObjLinChk; its cBgS_PolyInfo at 0x14, mActorId at 8
uint32_t movebox_attributes() { return GD(0x101CB424); }  // daObjMovebox::Act_c::M_attr: 13 records of 0x9C bytes
uint32_t movebox_wall_work() { return GD(0x1046A77C) + 0x7DC; }  // Bgc_c::M_wall_work: l_collisionWork.mWall[23]
// the block's width and height scale when the port sizes it
bool sized_block(uint32_t a, float& width, float& height) {
    if (g_stages.empty() || a < mem::kMem2Start || uint64_t(a) + kMoveboxBytes > mem::kMem2End || ld16(a + 8) != kMoveboxProc) return false;
    width = float(ldf32(a + 0x330)), height = float(ldf32(a + 0x334));  // fopAc_ac_c::scale
    return push_sized(width, height, float(ldf32(a + 0x338))) && by_name(current_stage()) != nullptr;
}
// Mthd_Create's first call (actor_condition bit 3 not yet set): the manifest's size, found by the block's home room
// and place among the stage's push block decorations
void exact_size(uint32_t a) {
    const Built* b = by_name(current_stage());
    if (!b) return;
    const int8_t room = int8_t(ld8(a + 0x2EC + 0x12));
    const double x = ldf32(a + 0x2EC), y = ldf32(a + 0x2F0), z = ldf32(a + 0x2F4);
    for (const auto& r : b->stage.rooms) {
        if (int(r.room) != room) continue;
        for (const auto& ra : r.actors) {
            const DecorVariant* d = ra.actor == "decoration" ? decor_variant(ra.actor, ra.variant) : nullptr;
            if (!d || !d->push || std::hypot(ra.position.x - x, ra.position.y - y, ra.position.z - z) > 2) continue;
            const double w = ra.decor.scale, h = push_height_scale(ra.decor.scale, ra.decor.scale_y);
            if (!push_sized(float(w), float(h), float(w))) return;
            stf32(a + 0x330, w), stf32(a + 0x334, h), stf32(a + 0x338, w);
            LOG("[mod-stages] %s/%s: push block %s: %.2f m wide, %.2f m high, %.0f cm a push", b->info.mod.c_str(), b->info.id.c_str(), ra.id.c_str(),
                push_width_units(w) / 100, push_height_units(w, ra.decor.scale_y) / 100, push_step_units(w));
            return;
        }
    }
}
// the sized attribute record in place of the type's while the block's call runs
struct AttrSwap {
    uint32_t at = 0;
    uint8_t saved[kMoveboxAttrBytes] = {};
    bool begin(uint32_t a) {
        float w = 1, h = 1;
        const uint32_t type = (ld32(a + 0xB0) >> 24) & 15;  // the parameter word's type (Mthd_Create: prm(4, 24))
        if (type >= kMoveboxTypes || !sized_block(a, w, h)) return false;
        at = movebox_attributes() + type * kMoveboxAttrBytes;
        std::memcpy(saved, mem::ptr(at), kMoveboxAttrBytes);
        uint8_t sized[kMoveboxAttrBytes];
        std::memcpy(sized, saved, kMoveboxAttrBytes);
        push_scale_attributes(sized, w, h);
        std::memcpy(mem::ptr(at), sized, kMoveboxAttrBytes);
        return true;
    }
    void end() {
        if (at) std::memcpy(mem::ptr(at), saved, kMoveboxAttrBytes);
        at = 0;
    }
};
}  // namespace
}  // namespace mod_stages

// daObjMovebox Mthd_Create(actor)
extern "C" void hook_0237A468(Cpu* c) {
    const uint32_t a = c->r[3];
    if (!g_stages.empty() && a >= mem::kMem2Start && uint64_t(a) + kMoveboxBytes <= mem::kMem2End && ld16(a + 8) == kMoveboxProc &&
        !(ld32(a + 0x2E4) & 8))
        exact_size(a);
    AttrSwap swap;
    const bool sized = swap.begin(a);
    f_0237A468_orig(c);
    if (sized) swap.end();
}
// daObjMovebox Mthd_Execute(actor): its whole step (the background's execute, its modes, its ground and wall checks)
extern "C" void hook_0237A6D4(Cpu* c) {
    const uint32_t a = c->r[3];
    AttrSwap swap;
    const bool sized = swap.begin(a);
    const uint32_t gx = sized ? ld32(a + kMoveboxGrid) : 0, gz = sized ? ld32(a + kMoveboxGrid + 4) : 0;
    f_0237A6D4_orig(c);
    if (!sized) return;
    swap.end();
    // a finished push (mGridX, mGridZ step by one): where the block came to rest, for the author (a few per session)
    static unsigned logged = 0;
    if ((ld32(a + kMoveboxGrid) != gx || ld32(a + kMoveboxGrid + 4) != gz) && logged < 200)
        LOG("[mod-stages] push block at room %d: pushed to step (%d, %d) from its place, at (%.0f, %.0f, %.0f)%s", int(int8_t(ld8(a + 0x2EC + 0x12))),
            int32_t(ld32(a + kMoveboxGrid)), int32_t(ld32(a + kMoveboxGrid + 4)), ldf32(a + 0x314), ldf32(a + 0x318), ldf32(a + 0x31C),
            ++logged == 200 ? " (further pushes not logged)" : "");
}
// daObjMovebox::Act_c::set_mtx(this): mMtx (its background's and culling matrix, 3 x 4 row-major) times the size
extern "C" void hook_02377764(Cpu* c) {
    const uint32_t a = c->r[3];
    f_02377764_orig(c);
    float w = 1, h = 1;
    if (!sized_block(a, w, h)) return;
    for (uint32_t row = 0; row < 3; ++row) {
        const uint32_t m = a + kMoveboxMtx + row * 16;
        stf32(m, ldf32(m) * w), stf32(m + 4, ldf32(m + 4) * h), stf32(m + 8, ldf32(m + 8) * w);
    }
}
// daObjMovebox::Bgc_c::chk_wall_pre(bgc, actor, lines, count, angle): whether a wall is in the way of a push, from the
// box's five wall lines (Bgc_c::wall_pos: its middle and its corners 1 unit in, the bottom ones 1 unit over the floor,
// each reaching a half width and 74 units ahead). In a mod stage the port asks wall_pos itself: a sized block one of
// its own steps ahead (74 times its width), and a floor switch (Kbota_A, its plate's rim 2.8 units high) is no wall,
// so any push block can be pushed onto a plate; Nintendo's stages keep the game's check.
extern "C" void hook_02376B14(Cpu* c) {
    const uint32_t bgc = c->r[3], a = c->r[4], count = c->r[6];
    if (g_stages.empty() || a < mem::kMem2Start || uint64_t(a) + kMoveboxBytes > mem::kMem2End || ld16(a + 8) != kMoveboxProc || count > 23 ||
        !by_name(current_stage())) {
        f_02376B14_orig(c);
        return;
    }
    float w = 1, h = 1;
    if (!sized_block(a, w, h)) w = 1;
    c->f[1].ps0 = double(float(74.0 * w));
    guest_call(c, GC(0x023765D0), {bgc, a, c->r[5], count, c->r[7]});  // Bgc_c::wall_pos
    bool wall = false;
    for (uint32_t i = 0; i < count && !wall; ++i) {
        const uint32_t at = bgc + kBgcWallPos + i * 12;  // mWallPos[i]: the line's hit, (0, 0, 0) when it met nothing
        if (!ld32(at) && !ld32(at + 4) && !ld32(at + 8)) continue;
        const uint32_t pid = ld32(movebox_wall_work() + i * kWallWorkBytes + kWallPolyActor);  // the hit polygon's actor
        bool plate = false;
        uint32_t n = ld32(GD(0x101F3328));  // g_fopAcTg_Queue
        for (unsigned k = 0; pid && n && k < 4096; ++k, n = ld32(n + 8)) {
            if (n < mem::kMem2Start || n + 0x10 > mem::kMem2End) break;
            const uint32_t o = ld32(n + 0xC);
            if (o >= mem::kMem2Start && o + 0x10 <= mem::kMem2End && ld32(o + 4) == pid) {
                plate = ld16(o + 8) == kSwpushProc;
                break;
            }
        }
        wall = !plate;
    }
    c->r[3] = wall ? 1 : 0;
}
// daObjSwpush rideCB(bg, plate, rider): a rider whose middle is on the plate's top sets its riding mode; a heavy plate
// (weight "heavy") goes down only for a heavy rider, and the game counts only Link in Iron Boots as one. In a mod stage a
// push block on the plate counts as heavy too, so a block (a stud of a puzzle) holds a heavy plate down and Link alone
// does not.
extern "C" void hook_0239705C(Cpu* c) {
    const uint32_t plate = c->r[4], rider = c->r[5];
    constexpr uint32_t kRidingMode = 0x480, kHeavyRiding = 0x485, kSwpushBytes = 0x4B4;
    const bool block = !g_stages.empty() && plate >= mem::kMem2Start && uint64_t(plate) + kSwpushBytes <= mem::kMem2End && rider >= mem::kMem2Start &&
                       uint64_t(rider) + 0x10 <= mem::kMem2End && ld16(plate + 8) == kSwpushProc && ld16(rider + 8) == kMoveboxProc &&
                       by_name(current_stage());
    if (!block) {
        f_0239705C_orig(c);
        return;
    }
    // this rider's own verdict: the riding mode from before (another rider this step) kept aside
    const uint8_t before = ld8(plate + kRidingMode);
    st8(plate + kRidingMode, 0);
    f_0239705C_orig(c);
    const uint8_t mine = ld8(plate + kRidingMode);
    st8(plate + kRidingMode, std::max(before, mine));
    if (mine) st8(plate + kHeavyRiding, 1);
}

// daPy_lk_c::changeFrontWallTypeProc(link): a wall 27 to 75 cm high in front of Link is a ledge he hops onto after
// pushing the stick into it for 5 steps (front wall type 6, procSmallJump), a higher one he climbs after 14 steps when
// it is a block he can take hold of (the game's grab delay; 7 otherwise). A sized push block that low (a stud) gets the
// grab delay too, so he takes hold of it with A as of the game's blocks and hops onto it only when he keeps walking into
// it: while the block is in front, his front wall type reads 1 (nothing to climb) until the 15th step.
extern "C" void hook_02418E00(Cpu* c) {
    const uint32_t link = c->r[3];
    constexpr uint32_t kFrontWallType = 0x68D5, kFrontWallTimer = 0x6994, kResetFlg0 = 0x3C0, kPolyActor = 0xCE0 + 8, kGrabDelay = 14;
    if (!g_stages.empty() && by_name(current_stage())) {
        guest_call(c, GC(0x023E3850), {link});  // daPy_lk_c::setFrontWallType: once a step (the original's own call returns at once)
        c->r[3] = link;
        if (ld8(link + kFrontWallType) == 6 && (ld32(link + kResetFlg0) & 8) && int16_t(ld16(link + kFrontWallTimer)) + 1 <= int(kGrabDelay)) {
            // the push-pull wall's actor (mPolyInfo's process id): a sized push block of this stage
            const uint32_t pid = ld32(link + kPolyActor);
            uint32_t n = ld32(GD(0x101F3328));  // g_fopAcTg_Queue
            for (unsigned k = 0; n && k < 4096; ++k, n = ld32(n + 8)) {
                if (n < mem::kMem2Start || n + 0x10 > mem::kMem2End) break;
                const uint32_t a = ld32(n + 0xC);
                float w = 1, h = 1;
                if (a >= mem::kMem2Start && a + 8 <= mem::kMem2End && ld32(a + 4) == pid && sized_block(a, w, h)) {
                    st8(link + kFrontWallType, 1);
                    break;
                }
            }
        }
    }
    f_02418E00_orig(c);
}

// ---- the dungeon map ------------------------------------------------------------------------------------------
// In a stage with a map (STAG map mode 1) the game's map screen shows its dungeon view (hdDungeonMap_c): a title
// banner, the floor buttons, Link's face beside his floor's button and the floor plan, all of the template
// dungeon. mod_stages_map.cpp sets the game's own page to the stage (dungeon_map_floors): its floor buttons get
// the stage's floors and labels, Link's face his floor, the boss icon the boss door's floor (with the compass),
// the banner the stage's title, and the template's plan is hidden. The buttons switch the floor shown as in
// Nintendo's dungeons (the game's own input and highlight). The port draws the plan of the floor the page shows,
// in the style of the game's plans (mod_stages_map_style.h), with the game's own map icons: the rooms Link has
// been in, the room he is in, his face and heading, the doors of the rooms on the map, the stairs to the other
// floors; with the dungeon map every room (the ones he hasn't been in faint); with the compass the closed chests
// and the boss. Places in the GamePad's 854 x 480 units (the TV's are 1.5 times).
namespace mod_stages_map {
extern uint32_t g_coordinator;
extern uint32_t g_page;
}
namespace mod_stages {
namespace {
constexpr char kMapOwner[] = "mod-stages map";
constexpr float kAreaX = 398, kAreaY = 88, kAreaW = 360, kAreaH = 346;  // the parchment
const Built* g_shown = nullptr;
uint32_t g_shown_screen = 2;
game_look::Look g_look(kMapOwner, "dungeon-map");  // the stairs' floor labels in the game's font

// The game's map icons, from its layouts (coloured with their panes' materials), at the size the game's page draws
// them (GamePad units, measured on Tower of the Gods' page).
struct Icon {
    const char* spec;
    float w, h;
    bool mirror = false;  // the picture is its right half mirrored (the floor arrow's pane mirrors its texture)
    uint32_t image = 0;
    bool failed = false;
};
enum IconId { kLinkFace, kLinkArrow, kChest, kBossSkull, kBossBase, kDoor, kStairs, kIconCount };
Icon g_icons[kIconCount] = {
    {"DungeonMapLink_00/MapLinkS_00^l#P_Link_00", 30, 30},
    {"DungeonMapLink_00/MapDirectionArrow_00^t#P_Direction_00", 16, 11},
    {"DungeonMapTreasure_00/MapTreasure_00^t#P_Treasure_00", 16, 12},
    {"DungeonMapBoss_00/MapBossIcon_00^q#P_BossIcon_00", 21, 18},
    {"DungeonMapBoss_00/MapBossIcon_01^q#P_BossIcon_01", 21, 5},
    {"DungeonMapDoor_00/MapDoor_00^t#P_Door_00", 20, 5},
    {"DungeonMapUp_00/MapFloorUpDown_00^t#P_Up_00", 18, 10, true},
};
uint32_t icon(IconId id) {
    Icon& i = g_icons[id];
    if (i.image || i.failed) return i.image;
    game_layouts::Image img;
    std::string error;
    if (!game_layouts::texture(std::string(i.spec) + "@2", img, error)) {
        i.failed = true;
        LOG("[mod-stages] map icon %s: %s", i.spec, error.c_str());
        return 0;
    }
    if (i.mirror) {  // the texture is the right half (the left half mirrored, as the pane's mirror wrap draws it)
        game_layouts::Image both;
        both.width = img.width * 2, both.height = img.height;
        both.rgba.resize(size_t(both.width) * both.height * 4);
        for (uint32_t y = 0; y < img.height; ++y)
            for (uint32_t x = 0; x < img.width; ++x)
                for (int ch = 0; ch < 4; ++ch) {
                    const uint8_t v = img.rgba[(size_t(y) * img.width + x) * 4 + ch];
                    both.rgba[(size_t(y) * both.width + x) * 4 + ch] = v;
                    both.rgba[(size_t(y) * both.width + both.width - 1 - x) * 4 + ch] = v;
                }
        img = std::move(both);
    }
    i.image = guestmods::hud::store().create_image(kMapOwner, img.width, img.height, img.width * 4, img.rgba.data(), img.rgba.size());
    return i.image;
}
void release_images() {
    auto& store = guestmods::hud::store();
    for (auto& b : g_stages)
        for (auto& r : b.map_rooms)
            for (uint32_t* h : {&r.image, &r.image_unvisited})
                if (*h) {
                    store.release(kMapOwner, *h);
                    *h = 0;
                }
    for (auto& i : g_icons) {
        if (i.image) store.release(kMapOwner, i.image);
        i.image = 0, i.failed = false;
    }
}
uint32_t g_highlighted = ~0u, g_highlight_page = 0;  // the floor shown the buttons were last told
void hide_map() {
    g_highlighted = ~0u;
    if (!g_shown) return;
    guestmods::hud::store().drop(kMapOwner);
    release_images();
    g_shown = nullptr;
}

// the room's pictures in the game's style (visited, faint), made once while the map is shown
void room_images(Built::MapRoom& r) {
    if (r.image) return;
    auto& store = guestmods::hud::store();
    if (r.custom) {  // the package's own picture: as it is, and faint (at 40 %) for a room only the dungeon map shows
        std::vector<uint8_t> faint = *r.custom;
        for (size_t i = 3; i < faint.size(); i += 4) faint[i] = uint8_t(faint[i] * 2 / 5);
        r.pad = 0;
        r.image = store.create_image(kMapOwner, r.custom_width, r.custom_height, r.custom_width * 4, r.custom->data(), r.custom->size());
        r.image_unvisited = store.create_image(kMapOwner, r.custom_width, r.custom_height, r.custom_width * 4, faint.data(), faint.size());
        return;
    }
    if (!r.rgba) return;
    const uint32_t big = std::max(r.width, r.height);
    // enlarged so the edge band stays thin and smooth when drawn (at most 1024 pixels a side)
    const uint32_t scale = std::max<uint32_t>(1, std::min<uint32_t>(big < 96 ? 4 : big < 192 ? 3 : 2, 1024 / std::max<uint32_t>(big, 1)));
    uint32_t w = 0, h = 0;
    const std::vector<uint8_t> la = room_shape(r.rgba->data(), r.width, r.height, scale, w, h);
    r.pad = double(w - r.width * scale) / 2 / scale * r.units;  // the rim outside the room, in world units
    const RoomPicture seen = colour_room(la, w, h, kRoomVisited), faint = colour_room(la, w, h, kRoomUnvisited);
    r.image = store.create_image(kMapOwner, w, h, w * 4, seen.rgba.data(), seen.rgba.size());
    r.image_unvisited = store.create_image(kMapOwner, w, h, w * 4, faint.rgba.data(), faint.rgba.size());
}

// What the map knows of the stage Link is in (game thread)
struct MapContext {
    Built* stage = nullptr;
    ss::LinkPlace place;
    uint32_t record = 0;  // the working stage record
    bool have_map = false, have_compass = false;
    uint32_t chests = 0;
    int link_floor = 1;
    std::vector<int> floors;
    bool visited(unsigned room) const { return room < 64 && ((ld32(record + 0x18 + 4 * (room >> 5)) >> (room & 31)) & 1); }
};
bool map_context(MapContext& m, bool test_items) {
    const Built* b = by_name(current_stage());
    if (!b || !b->stage.map || b->map_rooms.empty()) return false;
    m.stage = const_cast<Built*>(b);
    m.place = ss::link_place();
    const uint32_t save = ld32(kSavePtr);
    if (!save || !m.place.valid) return false;
    m.record = save + 0x20 + 0x778;
    // test aid: WWHD_TEST_MOD_STAGE_MAP_ITEMS=map,compass gives the stage's map and compass (its save group's
    // bits, kept with its saves) while its map page is shown, for map screenshots without the chests
    static const uint8_t items = [] {
        const char* e = getenv("WWHD_TEST_MOD_STAGE_MAP_ITEMS");
        return uint8_t(!e ? 0 : (strstr(e, "map") ? 1 : 0) | (strstr(e, "compass") ? 2 : 0));
    }();
    if (test_items && items && (ld8(m.record + 0x21) & items) != items) st8(m.record + 0x21, ld8(m.record + 0x21) | items);
    const uint8_t have = ld8(m.record + 0x21);
    m.have_map = have & 1, m.have_compass = have & 2;
    m.chests = ld32(m.record);
    for (const auto& r : b->map_rooms)
        if (int(r.room) == m.place.room) m.link_floor = r.floor;
    m.floors = map_floors(b->map_rooms, m.have_map, [&](unsigned room) { return m.visited(room); }, m.place.room);
    return true;
}
int room_floor(const Built& b, unsigned room) {
    for (const auto& r : b.map_rooms)
        if (r.room == room) return r.floor;
    return 0;
}
// the boss door's floor: the floor of the room behind it (its second room, else its first)
int boss_floor(const Built& b) {
    for (const auto& d : b.stage.doors)
        if (d.lock == "boss") {
            if (const int f = room_floor(b, d.b)) return f;
            return room_floor(b, d.a);
        }
    return 0;
}
}  // namespace

void hide_map_for_rebuild() { hide_map(); }

std::string map_floor_label(int floor) {
    static std::map<std::string, std::string> cache;
    auto game_text = [](const std::string& name) {
        auto it = cache.find(name);
        if (it != cache.end()) return it->second;
        std::string text;
        if (!game_layouts::message("DungeonMap_00/L_BtnFloor_00-T_Floor_00_" + name, text)) text.clear();
        while (!text.empty() && (text.back() == '\n' || text.back() == ' ')) text.pop_back();
        if (!text.empty()) cache[name] = text;  // (not kept while the game's pack is not open yet)
        return text;
    };
    return floor_label(floor, game_text);
}

bool dungeon_map_floors(DungeonMapFloors& out) {
    MapContext m;
    if (!map_context(m, true)) return false;
    out.floors = m.floors;
    out.link_floor = m.link_floor, out.link_room = m.place.room;
    out.boss_floor = m.have_compass ? boss_floor(*m.stage) : 0;
    out.title = m.stage->stage.map_title;
    return true;
}

bool corner_map(CornerMap& out) {
    out = {};
    const Built* b = by_name(current_stage());
    const auto p = ss::link_place();
    if (!b || !b->stage.map || !p.valid) return false;
    for (const auto& r : b->map_rooms) {
        if (int(r.room) != p.room || !r.rgba) continue;
        out.revision = r.revision;
        out.width = r.width; out.height = r.height; out.floor = r.floor;
        out.bounds[0] = float(r.x); out.bounds[1] = float(r.z);
        out.bounds[2] = float(r.x + r.width * r.units);
        out.bounds[3] = float(r.z + r.height * r.units);
        out.rgba = r.rgba;
        const uint32_t save = ld32(kSavePtr);
        const uint32_t rec = save ? save + 0x798 : 0;
        out.markers = corner_markers(b->stage, r.room, rec && (ld8(rec + 0x21) & 2), rec ? ld32(rec) : 0);
        return true;
    }
    return false;
}

void draw_map(Cpu* c) {
    namespace hud = guestmods::hud;
    const uint32_t coord = mod_stages_map::g_coordinator;
    const Built* b = by_name(current_stage());
    const bool shown = b && b->stage.map && !b->map_rooms.empty() && coord && ld32(coord + 0x60) == 1 && ld8(coord + 0x69);
    static const bool trace = [] { const char* e = getenv("WWHD_MOD_STAGE_MAP_TRACE"); return e && *e == '1'; }();
    if (trace) {
        static int last = -1;
        const int now = (b ? 1 : 0) | (b && b->stage.map ? 2 : 0) | (b && !b->map_rooms.empty() ? 4 : 0) | (coord && ld32(coord + 0x60) == 1 ? 8 : 0) |
                        (coord && ld8(coord + 0x69) ? 16 : 0);
        if (now != last) LOG("[mod-stages] map page: stage %d map %d pictures %d dungeon view %d visible %d", now & 1, (now >> 1) & 1, (now >> 2) & 1, (now >> 3) & 1, (now >> 4) & 1);
        last = now;
    }
    if (!shown) return hide_map();
    const uint32_t screen = input::pro_controller() ? 0 : 1;
    if (b != g_shown || screen != g_shown_screen) {
        hide_map();
        g_shown = b, g_shown_screen = screen;
    }
    MapContext m;
    if (!map_context(m, true)) return;
    Built& stage = *m.stage;
    const auto& p = m.place;
    // the floor shown: the game's page's (its floor buttons: floor i of the list is the game's mFirstFloor + i,
    // mod_stages_map.cpp), else Link's
    const uint32_t page = mod_stages_map::g_page;
    {  // the floor buttons: the game's page leaves their touches (GamePad) and the D-pad (the TV's menu page with the
       // Pro Controller) to the template dungeon's map, so the port takes them: the floor shown is set on the game's
       // page (mDisplayedFloor), which highlights its button as its own input does
        static bool was_touch = false;
        static uint32_t was_buttons = ~0u;  // (a button held when the page opens is no press)
        const input::PadState pad = input::read();
        int to = -1;
        const int now = page ? int(ld8(page + 0x3D0)) - int(ld8(page + 0x91F)) : -1;
        if (screen == 1) {
            if (pad.touch && !was_touch) to = floor_button_at(m.floors.size(), pad.tx * 854, pad.ty * 480);
        } else {
            const uint32_t down = pad.buttons & ~was_buttons;
            if (down & (input::kUp | input::kDown)) to = std::clamp(now + ((down & input::kUp) ? 1 : -1), 0, int(m.floors.size()) - 1);
        }
        was_touch = pad.touch, was_buttons = pad.buttons;
        if (page && (now < 0 || now >= int(m.floors.size()))) {  // (set before the page had the stage's floors)
            const auto at = std::find(m.floors.begin(), m.floors.end(), m.link_floor);
            if (to < 0 && at != m.floors.end()) st8(page + 0x3D0, uint8_t(ld8(page + 0x91F) + (at - m.floors.begin())));
        }
        if (page && to >= 0 && to < int(m.floors.size()) && to != now) {
            st8(page + 0x3D0, uint8_t(ld8(page + 0x91F) + to));
            if (const auto sound = story_notebook::game_ui().sound) sound(c, "SE_MENU_MINI_WINDOW_OPEN");
        }
        // the buttons' highlight follows the floor shown (hdDungeonMap_c::updateFloorParts), also when the page
        // opens or Link's floor changes it
        if (page && (ld8(page + 0x3D0) != g_highlighted || page != g_highlight_page)) {
            g_highlighted = ld8(page + 0x3D0), g_highlight_page = page;
            guest_call(c, GC(0x02656330), {page});
        }
    }
    const int shown_index = page ? int(ld8(page + 0x3D0)) - int(ld8(page + 0x91F)) : -1;
    const int floor = shown_index >= 0 && shown_index < int(m.floors.size()) ? m.floors[size_t(shown_index)] : m.link_floor;
    if (trace) {
        static int last_floor = 0, last_link = 0;
        static size_t last_count = 0;
        if (floor != last_floor || m.link_floor != last_link || m.floors.size() != last_count)
            LOG("[mod-stages] map page: floor %d shown, Link's %d, %zu floors (lowest %d; page floor %02X, first %02X)", floor, m.link_floor, m.floors.size(),
                m.floors.empty() ? 0 : m.floors[0], page ? ld8(page + 0x3D0) : 0, page ? ld8(page + 0x91F) : 0);
        last_floor = floor, last_link = m.link_floor, last_count = m.floors.size();
    }
    double x0 = 1e30, z0 = 1e30, x1 = -1e30, z1 = -1e30;  // every room of the floor: the map doesn't move as rooms are found
    for (const auto& r : stage.map_rooms)
        if (r.floor == floor) {
            x0 = std::min(x0, r.x), z0 = std::min(z0, r.z);
            x1 = std::max(x1, r.x + r.width * r.units), z1 = std::max(z1, r.z + r.height * r.units);
        }
    if (x1 <= x0 || z1 <= z0) return;
    const float k = screen == 0 ? 1.5f : 1.0f;
    const float margin = 22;
    const float scale = float(std::min((kAreaW - 2 * margin) / (x1 - x0), (kAreaH - 2 * margin) / (z1 - z0)));
    const float ox = kAreaX + (kAreaW - float(x1 - x0) * scale) / 2, oz = kAreaY + (kAreaH - float(z1 - z0) * scale) / 2;
    auto mx = [&](double x) { return (ox + float(x - x0) * scale) * k; };
    auto mz = [&](double z) { return (oz + float(z - z0) * scale) * k; };
    hud::Store& store = hud::store();
    const hud::Handle list = store.begin(kMapOwner, screen);
    if (!list) return;
    // a game icon centred at (x, y) (draw units), turned by `turn` radians clockwise
    auto put = [&](IconId id, float x, float y, float turn = 0, uint32_t rgba = 0xFFFFFFFF) {
        const uint32_t img = icon(id);
        if (!img) return;
        hud::Command c;
        c.anchor = hud::Anchor::TopLeft;
        c.w = g_icons[id].w * k, c.h = g_icons[id].h * k, c.x = x - c.w / 2, c.y = y - c.h / 2, c.rotation = turn, c.rgba = rgba;
        store.picture(kMapOwner, list, img, c);
    };
    auto on_map = [&](unsigned room) { return int(room) == p.room || m.visited(room) || m.have_map; };
    // the rooms: the faint ones (only the dungeon map shows them) under the ones Link has been in
    for (int pass = 0; pass < 2; ++pass)
        for (auto& r : stage.map_rooms) {
            if (r.floor != floor || !on_map(r.room)) continue;
            const bool seen = int(r.room) == p.room || m.visited(r.room);
            if (seen != (pass == 1)) continue;
            room_images(r);
            const uint32_t img = seen ? r.image : r.image_unvisited;
            if (!img) continue;
            hud::Command pic;
            pic.anchor = hud::Anchor::TopLeft;
            pic.x = mx(r.x - r.pad), pic.y = mz(r.z - r.pad);
            pic.w = float(r.width * r.units + 2 * r.pad) * scale * k, pic.h = float(r.height * r.units + 2 * r.pad) * scale * k;
            store.picture(kMapOwner, list, img, pic);
        }
    // the doors of the rooms on the map (the game's rule: a door shows with the map or once Link has been in a room on
    // either side), a mark across the doorway; a door between floors shows on both
    for (const auto& d : stage.stage.doors) {
        if (!door_on_floor(stage.map_rooms, d, floor) || !(on_map(d.a) || on_map(d.b))) continue;
        if (room_floor(stage, d.a) != room_floor(stage, d.b)) continue;  // stairs: below
        put(kDoor, mx(d.position.x), mz(d.position.z), float(-d.angle * 3.14159265358979323846 / 180));
    }
    // the stairs (doors and open passages between two floors; one mark for a pair of rooms), as the game marks them: the floor they lead to on
    // a blue plate in the game's font (its DungeonMapUp_00 / DungeonMapDown_00), the floor arrow beside it pointing
    // up or down, where the rooms meet
    std::vector<hud::Command> labels;  // TV units (game_look composes them in the game's font)
    std::set<std::pair<unsigned, unsigned>> stairways;  // one mark per pair of rooms (a staircase, not each of its doors)
    auto stairs = [&](unsigned a, unsigned b, double x, double z) {
        const int fa = room_floor(stage, a), fb = room_floor(stage, b);
        if (fa == fb || !(on_map(a) || on_map(b))) return;
        if (!stairways.insert({std::min(a, b), std::max(a, b)}).second) return;
        const int other = fa == floor ? fb : fb == floor ? fa : 0;
        if (!other) return;
        const bool up = other > floor;
        const float sx = mx(x), sz = mz(z);
        put(kStairs, sx, sz + (up ? -9.f : 9.f) * k, up ? 0.f : 3.14159265f, 0xFFFFFFD0);
        const std::string text = map_floor_label(other);
        const float size = 17;  // TV units
        const float tw = g_look.font_ready() ? g_look.measure(text, size) : size * 0.6f * float(text.size());
        const float cx = sx / k * 1.5f, cy = sz / k * 1.5f;
        hud::Command plate;
        plate.kind = hud::Command::Rect, plate.anchor = hud::Anchor::TopLeft, plate.rgba = 0x166A8CF0;
        plate.x = cx - tw / 2 - 4, plate.y = cy - size * 0.55f, plate.w = tw + 8, plate.h = size * 1.1f;
        labels.push_back(plate);
        hud::Command t;
        t.kind = hud::Command::Text, t.anchor = hud::Anchor::TopLeft, t.rgba = 0xFFFFFFFF, t.text = text, t.size = size;
        t.x = cx - tw / 2, t.y = cy - size * 0.55f;
        labels.push_back(t);
    };
    for (const auto& d : stage.stage.doors) stairs(d.a, d.b, d.position.x, d.position.z);
    for (const auto& [a, b2] : stage.stage.joins) {
        const Built::MapRoom *ra = nullptr, *rb = nullptr;
        for (const auto& r : stage.map_rooms) {
            if (r.room == a) ra = &r;
            if (r.room == b2) rb = &r;
        }
        if (!ra || !rb) continue;
        // where the two rooms' areas overlap (their middle when they don't)
        const double ax1 = ra->x + ra->width * ra->units, az1 = ra->z + ra->height * ra->units;
        const double bx1 = rb->x + rb->width * rb->units, bz1 = rb->z + rb->height * rb->units;
        double lx = std::max(ra->x, rb->x), hx = std::min(ax1, bx1), lz = std::max(ra->z, rb->z), hz = std::min(az1, bz1);
        if (lx > hx) lx = hx = ((ra->x + ax1) / 2 + (rb->x + bx1) / 2) / 2;
        if (lz > hz) lz = hz = ((ra->z + az1) / 2 + (rb->z + bz1) / 2) / 2;
        stairs(a, b2, (lx + hx) / 2, (lz + hz) / 2);
    }
    if (!labels.empty()) {
        if (!g_look.ui) g_look.ui = &story_notebook::game_ui();
        g_look.load_glyphs(c, story_notebook::font::texts_of(labels));
        std::vector<hud::Handle> images;
        labels = g_look.render(std::move(labels), images, screen);
        story_notebook::fit_to_screen(labels, screen);
        g_look.append(list, labels, images);
    }
    if (m.have_compass) {
        // the chests still closed (the game's page leaves the opened ones out)
        for (const auto& room : stage.stage.rooms) {
            if (room_floor(stage, room.room) != floor) continue;
            for (const auto& a : room.actors)
                if (a.actor == "chest" && a.flag < 32 && !((m.chests >> a.flag) & 1)) put(kChest, mx(a.position.x), mz(a.position.z));
        }
        // the boss: the game's skull at the boss door
        for (const auto& d : stage.stage.doors) {
            if (d.lock != "boss" || !door_on_floor(stage.map_rooms, d, floor)) continue;
            const float bx = mx(d.position.x), bz = mz(d.position.z);
            put(kBossBase, bx, bz + 7 * k);
            put(kBossSkull, bx, bz - 4 * k);
        }
    }
    if (floor == m.link_floor) {  // Link: his face and, beside it, the arrow of his heading (angle 0 faces +z: down)
        const float lx = mx(p.pos[0]), lz = mz(p.pos[2]);
        const double a = double(p.angle) * 3.14159265358979323846 / 32768.0;
        const float reach = 19 * k;
        put(kLinkArrow, lx + float(std::sin(a)) * reach, lz + float(std::cos(a)) * reach, float(3.14159265358979323846 - a));
        put(kLinkFace, lx, lz);
    }
    store.commit(kMapOwner, list);
}

}  // namespace mod_stages
