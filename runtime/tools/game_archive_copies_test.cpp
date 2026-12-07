// game_archive_copies.h: a game archive's renamed copy (Ah -> AhM): its name, the file the game is given, the demo's
// numbering of its files, and a second package's copy of the same archive refused.
#include "mods/game_archive_copies.h"
#include <cassert>
#include <cstdio>

int main() {
    namespace g = game_archive_copies;
    assert(g::copy_name("Ah") == "AhM" && g::copy_name("Kamome") == "KamomeM" && g::copy_name("Abcdefghijk").empty() && g::copy_name("").empty());
    std::string why;
    g::Copy hoho{"sky-island", "hoho_moves", "AhM", "Ah", "/data/game_copies/AhM.szs", "ah", {"ah_wait01", "ah_wait02", "startle", "arms_out"}, {"ah_body", "ah_eye.1"}, {"hou", "maba"}};
    assert(!g::any() && g::add(hoho, why) && g::any());
    assert(g::path_for("/vol/content/Common/Object/AhM.szs") == "/data/game_copies/AhM.szs");
    assert(g::path_for("/vol/content/Common/Object/Ah.szs").empty() && g::path_for("/vol/content/Common/Stage/AhM.szs").empty());  // the game's own Ah untouched
    assert(g::resource_index("AhM", "ah.bdl") == 1 && g::resource_index("AhM", "ah_wait01.bck") == 2 && g::resource_index("AhM", "startle.bck") == 4 && g::resource_index("AhM", "arms_out.bck") == 5);
    assert(g::resource_index("AhM", "ah_body.bti") == 6 && g::resource_index("AhM", "wave.bck") == -1 && g::resource_index("Ah", "ah.bdl") == -1);
    assert(g::resource_index("AhM", "maba.btp") == 9 && g::resource_index("AhM", "hou.btp") == 8);  // its eyes and cheeks after the textures
    assert(g::slots(hoho) == 10);
    // the editor's demo pickers: AhM among the archives, its files in resource order (resource_index agrees)
    assert(g::names() == std::vector<std::string>{"AhM"});
    {
        const auto f = g::files(hoho);
        assert(f.size() == 9 && f[0] == "ah.bdl" && f[4] == "arms_out.bck" && f[5] == "ah_body.bti" && f[8] == "maba.btp");
        for (size_t i = 0; i < f.size(); ++i) assert(g::resource_index("AhM", f[i]) == int32_t(i + 1));
    }
    // the same package again (a restart of the package): fine; another package's copy of Ah: refused
    assert(g::add(hoho, why));
    g::Copy other = hoho; other.mod = "other-mod";
    assert(!g::add(other, why) && why.find("made by sky-island") != std::string::npos);
    g::Copy wrong = hoho; wrong.name = "AhX";
    assert(!g::add(wrong, why) && why.find("must be named AhM") != std::string::npos);
    g::Copy empty = hoho; empty.mod = "sky-island"; empty.clips.clear();
    assert(!g::add(empty, why));
    g::remove_mod("sky-island");
    assert(!g::any() && g::path_for("/vol/content/Common/Object/AhM.szs").empty() && g::add(other, why));
    std::puts("game archive copies: ok");
    return 0;
}
