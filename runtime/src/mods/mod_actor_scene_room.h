// SPDX-License-Identifier: MPL-2.0
// Mod actors a scene holds (mod_actor::begin_scene) live in the stage's process layer while it holds them: the game
// unloads a room under a running scene (sea rooms follow where Link is), and a room scene's delete takes every actor
// of its layer along (fpcDt_ToDeleteQ through fpcLyIt_OnlyHereLY), leased characters too. Once no scene holds the
// actor any more, its next execute takes it back to the room it came from, or deletes it when that room is gone
// (story_actors makes it again when the room loads). Pure bookkeeping, unit-tested in mod_actor_scene_room_test.cpp.
#pragma once
#include <cstdint>
#include <functional>
#include <map>

namespace mod_actor_scene_room {

enum class Back { None, Room, Delete };

class Rooms {
public:
    // the actor of `process` went from room `room`'s layer to the stage's
    void moved(uint32_t process, int room) { rooms_[process] = room; }
    bool holds(uint32_t process) const { return rooms_.count(process) != 0; }
    // no scene holds it any more: back to its room (`room` set) when `room_alive` says the room's scene is there, else
    // deleted; None when it never moved
    Back release(uint32_t process, const std::function<bool(int)>& room_alive, int& room) {
        const auto it = rooms_.find(process);
        if (it == rooms_.end()) return Back::None;
        room = it->second;
        rooms_.erase(it);
        return room_alive(room) ? Back::Room : Back::Delete;
    }
    void clear() { rooms_.clear(); }  // a state load: the processes are new
    size_t size() const { return rooms_.size(); }

private:
    std::map<uint32_t, int> rooms_;
};

}  // namespace mod_actor_scene_room
