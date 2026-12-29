// Issue #757: the Steam overlay watcher (platform/steam_overlay.cpp) end to end over its X connection, against
// a stand-in libxcb (fake_xcb.cpp) with Steam's Gaming Mode layout: the game on the second Xwayland server
// (DISPLAY=:1, no gamescope properties on its root), gamescope's focus properties on the first one (:0).
// Usage: steam_overlay_xcb_test <path of the stand-in libxcb>
#include <cassert>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "platform/steam_overlay.h"

static std::mutex g_log_mu;
static std::vector<std::string> g_log;
void log_msg(const char* fmt, ...) {
    char b[1024];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof b, fmt, a);
    va_end(a);
    std::lock_guard lk(g_log_mu);
    g_log.push_back(b);
    printf("%s\n", b);
}
static int log_count(const char* part) {
    std::lock_guard lk(g_log_mu);
    int n = 0;
    for (auto& l : g_log) n += l.find(part) != std::string::npos;
    return n;
}
// waits up to 3 s for `ok` (the watcher reads every 100 ms)
static bool within(const std::function<bool()>& ok) {
    for (int i = 0; i < 300; i++) {
        if (ok()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return ok();
}

int main(int argc, char** argv) {
    if (argc < 2) { fprintf(stderr, "usage: steam_overlay_xcb_test <stand-in libxcb>\n"); return 2; }
    void* lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    assert(lib && "the stand-in libxcb");
    auto set = reinterpret_cast<void (*)(const char*, const uint32_t*, int, int)>(dlsym(lib, "fake_xcb_set"));
    auto broken = reinterpret_cast<void (*)()>(dlsym(lib, "fake_xcb_break"));
    auto connects = reinterpret_cast<int (*)()>(dlsym(lib, "fake_xcb_connects"));
    assert(set && broken && connects);
    auto prop = [&](const char* name, std::vector<uint32_t> v) { set(name, v.data(), (int)v.size(), 1); };
    constexpr uint32_t game = 3127458921u;
    prop("GAMESCOPE_FOCUSABLE_APPS", {769, game});
    prop("GAMESCOPE_FOCUSED_APP", {game});
    prop("GAMESCOPE_FOCUSED_APP_GFX", {game});

    // Gaming Mode: gamescope's environment, the game on the second Xwayland server
    setenv("WWHD_TEST_XCB_LIBRARY", argv[1], 1);
    setenv("DISPLAY", ":1", 1);
    setenv("XDG_CURRENT_DESKTOP", "gamescope", 1);
    setenv("GAMESCOPE_WAYLAND_DISPLAY", "gamescope-0", 1);
    unsetenv("WWHD_STEAM_OVERLAY");
    unsetenv("WWHD_GAMESCOPE_DISPLAY");
    steam_overlay::start();
    // found on :0 (DISPLAY=:1 is the game's server, without gamescope's properties)
    assert(within([&] { return log_count("watching gamescope's focus on display :0") == 1; }));
    assert(!steam_overlay::open());
    // the Quick Access menu: Steam's overlay window takes the input focus
    prop("GAMESCOPE_FOCUSED_APP", {769});
    assert(within([] { return steam_overlay::open(); }));
    assert(log_count("gamescope focus app 769, shown app 3127458921") == 1);
    prop("GAMESCOPE_FOCUSED_APP", {game});
    assert(within([] { return !steam_overlay::open(); }));
    // the Steam menu (Home): Steam's window in front
    prop("GAMESCOPE_FOCUSED_APP", {769}); prop("GAMESCOPE_FOCUSED_APP_GFX", {769});
    assert(within([] { return steam_overlay::open(); }));
    prop("GAMESCOPE_FOCUSED_APP", {game}); prop("GAMESCOPE_FOCUSED_APP_GFX", {game});
    assert(within([] { return !steam_overlay::open(); }));
    // an overlay window without an app id (gamescope writes the property with no items)
    prop("GAMESCOPE_FOCUSED_APP", {});
    assert(within([] { return steam_overlay::open(); }));
    // the connection ends (gamescope restarted) while Steam has the input: not "open" any more, found again
    const int before = connects();
    broken();
    assert(within([&] { return log_count("the connection to display :0 ended") == 1; }));
    assert(within([&] { return log_count("watching gamescope's focus on display :0") == 2; }));
    assert(connects() > before);
    assert(within([] { return steam_overlay::open(); }));  // still the overlay after reconnecting
    prop("GAMESCOPE_FOCUSED_APP", {game});
    assert(within([] { return !steam_overlay::open(); }));
    puts("steam_overlay_xcb_test: gamescope's root found on :0 next to the game's :1; Quick Access menu, Steam menu and an "
         "overlay without app id read as open, the game's focus as closed; a broken connection is found again: passed");
    std::_Exit(0);  // the watcher thread is detached and runs for the process
}
