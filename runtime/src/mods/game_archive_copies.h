#pragma once
// Renamed player-local copies of game character archives with a package's own clips (model kind "game_clips";
// tools/story_mods/game_clips.py; docs/mod-sdk-v3.md "Own clips on a game character").
//
// The copy of the game's archive Ah is AhM: the same model, materials, shaders and textures under their own names,
// with the package's clips after the game's own. The game's Ah is never touched. The copy lives in the player's mod
// data (made from the player's own game files when the package starts, never in a package) and is served to the game
// at /vol/content/Common/Object/AhM.szs. The game's resource id table doesn't know it, so while it is loaded the port
// builds its resource table (the model at 1, the clips from 2 in their order, then the textures by name), and a demo
// asks for its files by those numbers: a demo model actor {"model": {"archive": "AhM", "file": "ah.bdl"}} with clips
// {"archive": "AhM", "file": "startle.bck"}.
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace game_archive_copies {
struct Copy {
    std::string mod, model_id;  // the package and its model declaration
    std::string name, archive;  // AhM, the copy of Ah
    std::string path;           // the copy's file in the player's mod data
    std::string model;          // the model in it (ah)
    std::vector<std::string> clips, textures;  // in the copy's resource order (the game's clips first)
    std::vector<std::string> btps;             // its texture pattern animations ("maba": the blink), after the textures
};
inline constexpr size_t kMaxName = 11;  // a demo's archive names (demo_scene_parse.h)
// the copy's name for a game archive: its name with an M; empty when that is too long
inline std::string copy_name(const std::string& archive) { return archive.empty() || archive.size() + 1 > kMaxName ? std::string() : archive + "M"; }
// Registers a prepared copy. Refused (with `why`) when another package's copy has that name, when the name isn't
// copy_name(archive), or when it has no model or clips. remove_mod: the package's copies go. path_for:
// "/vol/content/Common/Object/<name>.szs" of a registered copy -> its file. resource_index: a demo's file of a copy ->
// its number in the copy's resource table (the model "<model>.bdl" 1, a clip "<clip>.bck" 2 + its place, a texture
// after the clips; -1 otherwise). slots: the table's size.

namespace detail {
inline std::mutex g_mutex;
inline std::map<std::string, Copy> g_copies;  // by name
}  // namespace detail
using detail::g_mutex;
using detail::g_copies;
inline bool add(const Copy& copy, std::string& why) {
    if (copy.name != copy_name(copy.archive) || copy.name.empty()) return why = "the copy of " + copy.archive + " must be named " + copy_name(copy.archive), false;
    if (copy.model.empty() || copy.clips.empty() || copy.path.empty()) return why = "the copy " + copy.name + " has no model, clips or file", false;
    std::lock_guard lock(g_mutex);
    if (const auto found = g_copies.find(copy.name); found != g_copies.end() && (found->second.mod != copy.mod || found->second.model_id != copy.model_id))
        return why = "the copy " + copy.name + " is made by " + found->second.mod + " (model " + found->second.model_id + ") already: one package's own clips per game archive", false;
    g_copies[copy.name] = copy;
    return true;
}
inline void remove_mod(const std::string& mod) {
    std::lock_guard lock(g_mutex);
    for (auto it = g_copies.begin(); it != g_copies.end();) it = it->second.mod == mod ? g_copies.erase(it) : std::next(it);
}
inline const Copy* find(const std::string& name) {
    std::lock_guard lock(g_mutex);
    const auto found = g_copies.find(name);
    return found == g_copies.end() ? nullptr : &found->second;  // (entries stay until their package goes)
}
inline std::string path_for(const std::string& guest_path) {
    constexpr const char* prefix = "/vol/content/Common/Object/";
    if (guest_path.rfind(prefix, 0) != 0 || guest_path.size() < 27 + 5 || guest_path.compare(guest_path.size() - 4, 4, ".szs") != 0) return {};
    const std::string name = guest_path.substr(27, guest_path.size() - 27 - 4);
    std::lock_guard lock(g_mutex);
    const auto found = g_copies.find(name);
    return found == g_copies.end() ? std::string() : found->second.path;
}
inline int32_t resource_index(const std::string& archive, const std::string& file) {
    std::lock_guard lock(g_mutex);
    const auto found = g_copies.find(archive);
    if (found == g_copies.end()) return -1;
    const Copy& c = found->second;
    if (file == c.model + ".bdl") return 1;
    for (size_t i = 0; i < c.clips.size(); ++i)
        if (file == c.clips[i] + ".bck") return int32_t(2 + i);
    for (size_t i = 0; i < c.textures.size(); ++i)
        if (file == c.textures[i] + ".bti") return int32_t(2 + c.clips.size() + i);
    for (size_t i = 0; i < c.btps.size(); ++i)
        if (file == c.btps[i] + ".btp") return int32_t(2 + c.clips.size() + c.textures.size() + i);
    return -1;
}
// The registered copies' names (the editor's demo pickers list them with the game's archives) and a copy's files as
// a demo names them, in its resource order: "<model>.bdl", "<clip>.bck" each, "<texture>.bti" each.
inline std::vector<std::string> names() {
    std::lock_guard lock(g_mutex);
    std::vector<std::string> out;
    for (const auto& [name, copy] : g_copies) out.push_back(name);
    return out;
}
inline std::vector<std::string> files(const Copy& c) {
    std::vector<std::string> out{c.model + ".bdl"};
    for (const auto& clip : c.clips) out.push_back(clip + ".bck");
    for (const auto& t : c.textures) out.push_back(t + ".bti");
    for (const auto& b : c.btps) out.push_back(b + ".btp");
    return out;
}
inline bool any() { std::lock_guard lock(g_mutex); return !g_copies.empty(); }  // (mod_actor installs the archive table hook for them)
inline uint32_t slots(const Copy& copy) { return uint32_t(2 + copy.clips.size() + copy.textures.size() + copy.btps.size()); }
}  // namespace game_archive_copies
