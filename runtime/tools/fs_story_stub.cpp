// The file system tests (mod_content_fs_test, language_source_test) without the story layouts and the player
// models: hle/fs.cpp asks them about the game's reads; here they serve nothing, so every read goes to the game's
// own file (as in a session without the story system). The extended item icon pack is the real one (item_icons.cpp,
// linked for the text merge's archives): with no mod items it serves nothing either.
#include <string>

namespace story_lyt_screen {
std::string archive_for(const std::string&) { return ""; }
}  // namespace story_lyt_screen
namespace player_models {
void note_open(const std::string&, const std::string&) {}
}  // namespace player_models
