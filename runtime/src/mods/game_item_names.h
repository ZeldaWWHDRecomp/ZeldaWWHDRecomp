#pragma once
// One name for each of the game's item kinds a mod puts in a chest (editor MCP gap 7): the stage chests, the world
// chests and the charts read the same names. The canonical ones are green_rupee ... silver_rupee and heart_piece;
// the older spellings rupee_green ... rupee_silver and piece_of_heart are read as the same item (old packages keep
// working). Plain C++, no game state.
#include <string>

namespace game_item_names {
inline std::string canonical(const std::string& name) {
    static const char* const kColours[] = {"green", "blue", "yellow", "red", "purple", "orange", "silver"};
    for (const char* c : kColours)
        if (name == std::string("rupee_") + c) return std::string(c) + "_rupee";
    if (name == "piece_of_heart") return "heart_piece";
    return name;
}
inline constexpr const char* kAliasNote = "rupee_green ... rupee_silver and piece_of_heart are read as the same";
}  // namespace game_item_names
