// Two copies on one computer (platform/local_coop_plan.h): the windows' places, the second copy's arguments and
// environment, and its folder's first copy.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include "platform/local_coop_plan.h"

#define CHECK(x)                                                                      \
    do {                                                                              \
        if (!(x)) std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x), std::exit(1); \
    } while (0)

using namespace local_coop;
namespace fs = std::filesystem;

static bool eq(const Rect& a, const Rect& b) { return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h; }
static std::string read(const fs::path& p) {
    std::ifstream in(p);
    return {std::istreambuf_iterator<char>(in), {}};
}
static void write(const fs::path& p, const std::string& s) {
    fs::create_directories(p.parent_path());
    std::ofstream(p) << s;
}

int main() {
    const std::vector<Rect> one = {{0, 0, 1920, 1080}}, two = {{0, 0, 1921, 1081}, {1921, 0, 1280, 720}};
    CHECK(eq(place(kSideBySide, 0, 0, one), {0, 0, 960, 1080}));
    CHECK(eq(place(kSideBySide, 1, 0, one), {960, 0, 960, 1080}));
    CHECK(eq(place(kTopBottom, 0, 0, one), {0, 0, 1920, 540}));
    CHECK(eq(place(kTopBottom, 1, 0, one), {0, 540, 1920, 540}));
    // odd sizes: the halves meet, nothing left over
    CHECK(eq(place(kSideBySide, 1, 0, two), {960, 0, 961, 1081}));
    CHECK(eq(place(kTopBottom, 1, 0, two), {0, 540, 1921, 541}));
    CHECK(eq(place(kScreens, 0, 0, two), {0, 0, 1921, 1081}));
    CHECK(eq(place(kScreens, 1, 0, two), {1921, 0, 1280, 720}));
    CHECK(eq(place(kScreens, 1, 1, two), {0, 0, 1921, 1081}));   // the next screen wraps
    CHECK(eq(place(kSideBySide, 0, 7, one), {0, 0, 960, 1080}));  // a screen that is gone: the first
    CHECK(eq(place(kSideBySide, 0, 0, {}), {0, 0, 0, 0}));

    int l = 0, s = 0, sc = 0;
    CHECK(parse_place(encode_place(kTopBottom, 1, 2).c_str(), l, s, sc) && l == kTopBottom && s == 1 && sc == 2);
    CHECK(!parse_place(nullptr, l, s, sc) && !parse_place("3:0:0", l, s, sc) && !parse_place("0:2:0", l, s, sc));

    const auto args = child_args({"wwhd", "--game", "g", "--save", "s1", "--user-dir", "u1", "--fullscreen", "--trace"}, "u2", "s2");
    CHECK((args == std::vector<std::string>{"wwhd", "--game", "g", "--trace", "--user-dir", "u2", "--save", "s2"}));

    const Vars parent = {{"HOME", "/h"}, {"WWHD_STATE_DIR", "/u1/states"}, {"WWHD_SHADER_CACHE", "/u1/c"}, {"WWHD_COOP", "host"},
                         {"WWHD_LOCAL_PLACE", "0:0:0"}, {"WWHD_NO_AUDIO", "0"}, {"WWHD_NO_HOST_INPUT", "1"}};
    const Vars env = child_env(parent, {{"WWHD_STATE_DIR", "/u2/states"}, {"WWHD_NO_AUDIO", "1"}});
    CHECK((env == Vars{{"HOME", "/h"}, {"WWHD_NO_HOST_INPUT", "1"}, {"WWHD_STATE_DIR", "/u2/states"}, {"WWHD_NO_AUDIO", "1"}}));

    const fs::path root = fs::temp_directory_path() / ("local_coop_test." + std::to_string(std::rand()) + std::to_string((long long)fs::file_time_type::clock::now().time_since_epoch().count()));
    const fs::path one_dir = root / "one", two_dir = root / "one" / "local-coop" / "player2";
    write(one_dir / "save/user/file", "first");
    write(one_dir / "controls.json", "{}");
    write(one_dir / "elsewhere/linked", "linked");
    std::error_code ec;
    fs::create_symlink(one_dir / "elsewhere/linked", one_dir / "save/link", ec);
    const bool linked = !ec;
    const std::vector<Seed> seeds = {{one_dir / "save", "save"}, {one_dir / "controls.json", "controls.json"},
                                     {one_dir / "missing", "missing"}};
    std::string why;
    CHECK(seed_folder(two_dir, seeds, why));
    CHECK(read(two_dir / "save/user/file") == "first" && read(two_dir / "controls.json") == "{}");
    CHECK(!fs::exists(two_dir / "missing"));
    if (linked) CHECK(!fs::is_symlink(two_dir / "save/link") && read(two_dir / "save/link") == "linked");
    // player 2's changes stay its own, and a second start copies nothing
    write(two_dir / "save/user/file", "second");
    write(one_dir / "save/user/new", "later");
    CHECK(seed_folder(two_dir, seeds, why));
    CHECK(read(two_dir / "save/user/file") == "second" && read(one_dir / "save/user/file") == "first");
    CHECK(!fs::exists(two_dir / "save/user/new"));
    fs::remove_all(root);
    std::puts("local_coop_test: ok");
}
