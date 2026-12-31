// "Play on this computer" (coop_local.h). Player 1's copy hosts on 127.0.0.1 and starts a second copy that joins it:
// its own folder (copied from player 1's once, platform/local_coop_plan.h), one controller each (platform/pad_choice.h),
// windows side by side, one above the other or one per screen, sound from player 1 only. Nothing of the session is saved:
// closing player 2 puts player 1's settings and window back; closing player 1 closes player 2.
#include "coop_local.h"

#ifdef __ANDROID__
namespace mods::coop::local {
void draw() {}
void tick() {}
}  // namespace mods::coop::local
#else

#ifdef _WIN32
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "code_mods.h"
#include "coop_access.h"
#include "coop_sync.h"
#include "packages.h"
#include "imgui.h"
#include "runtime.h"
#include "../aspect.h"
#include "../input.h"
#include "../overlay/hostui.h"
#include "../platform/host.h"
#include "../platform/local_coop_plan.h"
#include "../platform/pad_choice.h"

namespace mods::coop::local {
namespace {

namespace fs = std::filesystem;
namespace plan = ::local_coop;

std::atomic<bool> g_running{false};  // player 2's copy runs
std::string g_message;               // main thread: why it did not start
struct Before {                      // main thread: what player 1's copy goes back to
    sync::Settings coop;
    int drc = -1, aspect = 0;
} g_before;

const char* env(const char* name) { return std::getenv(name); }
std::string text(const fs::path& p) {  // UTF-8
    const auto s = p.u8string();
    return {s.begin(), s.end()};
}
bool second_copy() { return env("WWHD_LOCAL_PARENT") != nullptr; }

fs::path player2_dir() { return fs::u8path(host::config_dir()) / "local-coop" / "player2"; }

// a free UDP port on loopback (0: none)
int free_port() {
#ifdef _WIN32
    static const bool wsa = [] { WSADATA d; return WSAStartup(MAKEWORD(2, 2), &d) == 0; }();
    if (!wsa) return 0;
    const SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s == INVALID_SOCKET) return 0;
    int len = sizeof(sockaddr_in);
#else
    const int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return 0;
    socklen_t len = sizeof(sockaddr_in);
#endif
    sockaddr_in a{};
    a.sin_family = AF_INET, a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int port = 0;
    if (bind(s, (sockaddr*)&a, sizeof a) == 0 && getsockname(s, (sockaddr*)&a, &len) == 0) port = ntohs(a.sin_port);
#ifdef _WIN32
    closesocket(s);
#else
    close(s);
#endif
    return port;
}

// what player 2's folder starts from: the save, the controls and settings, the mods and the prepared shaders. Not the
// online identity (player 2 is another player), save states, achievements or logs.
std::vector<plan::Seed> seeds() {
    const fs::path config = fs::u8path(host::config_dir());
    auto or_env = [](const char* name, const fs::path& other) {
        const char* e = env(name);
        return e && *e ? fs::u8path(e) : other;
    };
    std::vector<plan::Seed> out = {
        {fs::u8path(config::save_dir), "save"},
        {or_env("WWHD_CONTROLS", config / "controls.json"), "controls.json"},
        {or_env("WWHD_SETTINGS", config / "settings.ini"), "settings.ini"},
        {or_env("WWHD_MOD_MANAGER_DIR", config / "ModManager"), "ModManager"},
        {config / "shader-prebuild", "shader-prebuild"},
        {config / "shadercache", "shadercache"},
    };
#ifdef __APPLE__
    const char* home = env("HOME");
    out.push_back({or_env("WWHD_DISPLAY_SETTINGS", fs::u8path(home ? home : ".") / "Library/Application Support/wwhd/display.plist"),
                   "display.plist"});
#endif
    return out;
}

plan::Vars own_environment() {
    plan::Vars out;
#ifdef _WIN32
    for (wchar_t* block = GetEnvironmentStringsW(); block && *block; block += wcslen(block) + 1) {
        const std::string one = host::utf8(block);
        if (const size_t eq = one.find('=', 1); eq != std::string::npos) out.push_back({one.substr(0, eq), one.substr(eq + 1)});
    }
#else
    for (char** e = environ; e && *e; e++)
        if (const char* eq = std::strchr(*e, '=')) out.push_back({std::string((const char*)*e, eq), eq + 1});
#endif
    return out;
}

void finished();

#ifdef _WIN32
std::wstring quoted(const std::wstring& a) {  // as CommandLineToArgvW reads it back
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (const wchar_t c : a) {
        if (c == L'\\') { slashes++; continue; }
        out.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        out += c, slashes = 0;
    }
    out.append(slashes * 2, L'\\');
    return out + L"\"";
}
bool spawn(const std::vector<std::string>& args, const plan::Vars& vars, std::string& why) {
    std::wstring line, block;
    for (const std::string& a : args) line += (line.empty() ? L"" : L" ") + quoted(fs::u8path(a).wstring());
    for (const auto& [n, v] : vars) block += fs::u8path(n + "=" + v).wstring(), block += L'\0';
    block += L'\0';
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    const std::wstring exe = fs::u8path(args[0]).wstring();
    if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_UNICODE_ENVIRONMENT, block.data(), nullptr, &si, &pi)) {
        why = "error " + std::to_string(GetLastError());
        return false;
    }
    CloseHandle(pi.hThread);
    std::thread([h = pi.hProcess] {
        WaitForSingleObject(h, INFINITE);
        CloseHandle(h);
        hostui::post(finished);
    }).detach();
    return true;
}
#else
bool spawn(const std::vector<std::string>& args, const plan::Vars& vars, std::string& why) {
    std::vector<std::string> kept;
    for (const auto& [n, v] : vars) kept.push_back(n + "=" + v);
    std::vector<char*> argv, envp;
    for (const std::string& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    for (std::string& s : kept) envp.push_back(s.data());
    argv.push_back(nullptr), envp.push_back(nullptr);
    // player 1's open files and sockets stay its own
    for (int fd = 3; fd < 1024; fd++)
        if (const int f = fcntl(fd, F_GETFD); f >= 0) fcntl(fd, F_SETFD, f | FD_CLOEXEC);
    pid_t pid = 0;
    if (const int err = posix_spawn(&pid, args[0].c_str(), nullptr, nullptr, argv.data(), envp.data())) {
        why = std::strerror(err);
        return false;
    }
    std::thread([pid] {
        int status = 0;
        waitpid(pid, &status, 0);
        hostui::post(finished);
    }).detach();
    return true;
}
#endif

// main thread: player 2's copy has ended
void finished() {
    LOG("[local co-op] player 2's game has closed");
    g_running = false;
    sync::set_settings(g_before.coop);
    pad_choice::set_session("");
    hostui::split_window(-1, 0, 0);
    if (g_before.drc >= 0) hostui::set_drc_mode_for_session(g_before.drc);
    aspect::set_mode(g_before.aspect);
}

// main thread; pad 0: no controller chosen (scripted tests)
bool start(uint64_t pad0, uint64_t pad1, int layout, bool fill, std::string& why) {
    const sync::Settings now = sync::settings();
    if (second_copy()) why = "this is player 2's game";
    else if (g_running) why = "player 2's game already runs";
    else if (!now.notice_ok) why = "accept the privacy notice first";
    else if (now.on) why = "switch Online co-op off first";
    else if (!mods::packages::startup_save_profile().empty()) why = "not with a mod that keeps a separate save";
    else if (layout == plan::kScreens && hostui::screen_count() < 2) why = "there is only one screen";
    if (!why.empty()) return false;

    const fs::path dir = player2_dir();
    std::error_code ec;
    const bool first = !fs::exists(dir, ec);
    if (!plan::seed_folder(dir, seeds(), why)) return false;
    if (first) hostui::copy_graphics_options(text(dir));

    const auto list = input::controllers();
    const auto present = pad_choice::devices_of(list);
    std::string spec[2];
    for (const auto& d : present) {
        if (d.id == pad0) spec[0] = pad_choice::encode(pad_choice::spec_of(d, present));
        if (d.id == pad1) spec[1] = pad_choice::encode(pad_choice::spec_of(d, present));
    }
    if ((pad0 && spec[0].empty()) || (pad1 && spec[1].empty())) { why = "a chosen controller is not connected"; return false; }

    const int port = free_port();
    if (!port) { why = "no free network port on this computer"; return false; }
    std::random_device random;
    const std::string code = access::new_code(random);
    const int screen = hostui::window_screen();
#ifdef _WIN32
    const std::string parent = std::to_string(GetCurrentProcessId());
#else
    const std::string parent = std::to_string(getpid());
#endif
    auto in = [&](const char* name) { return text(dir / name); };
    plan::Vars set = {
        {"WWHD_USER_DIR", text(dir)},
        {"WWHD_STATE_DIR", in("states")},
        {"WWHD_SETTINGS", in("settings.ini")},
        {"WWHD_DISPLAY_SETTINGS", in("display.plist")},
        {"WWHD_LOG_FILE", in("wwhd.log")},
        {"WWHD_KEEP_BUILD", "1"},
        {"WWHD_NO_AUDIO", "1"},
        {"WWHD_FULLSCREEN", "0"},
        {"WWHD_DRC_MODE", "auto"},
        {"WWHD_LOCAL_PLACE", plan::encode_place(layout, 1, screen)},
        {"WWHD_LOCAL_PARENT", parent},
        {"WWHD_COOP", "join:127.0.0.1:" + std::to_string(port)},
        {"WWHD_COOP_LOOPBACK", "1"},
        {"WWHD_COOP_CODE", code},
        {"WWHD_COOP_NOTICE_OK", "1"},
        {"WWHD_COOP_NAME", "Player 2"},
        {"WWHD_COOP_TUNIC", "1"},
        {"WWHD_COOP_VOICE", "0"},
    };
    if (!spec[1].empty()) set.push_back({"WWHD_CONTROLLER", spec[1]});
    if (fill) set.push_back({"WWHD_ASPECT", "window"});
    if (env("WWHD_MOD_MANAGER_DIR")) set.push_back({"WWHD_MOD_MANAGER_DIR", in("ModManager")});
    if (env("WWHD_MODS_TRACE")) set.push_back({"WWHD_MODS_TRACE", in("mods-trace.log")});  // a log of its own

    std::vector<std::string> args = mods::code::launch_arguments();
    if (args.empty()) { why = "the start arguments are unknown"; return false; }
    args[0] = host::executable_path();
    args = plan::child_args(args, text(dir), in("save"));
    if (!spawn(args, plan::child_env(own_environment(), set), why)) return false;

    g_before.coop = now;
    g_before.drc = hostui::drc_modes() ? hostui::drc_mode() : -1;
    g_before.aspect = aspect::mode();
    g_running = true;
    if (!spec[0].empty()) pad_choice::set_session(spec[0], pad0);
    sync::Settings s = now;
    s.on = true, s.role = 0, s.server = false, s.internet = false, s.loopback = true, s.port = port, s.code = code;
    sync::set_settings(s);
    // the game's GamePad screen: no window of its own; over the picture while the game has a menu up
    if (g_before.drc >= 0) hostui::set_drc_mode_for_session(2 /* gfx::kDrcAuto */);
    if (fill) aspect::set_mode(aspect::kWindow);
    hostui::split_window(layout, 0, screen);
    LOG("[local co-op] player 2's game started (folder %s)", text(dir).c_str());
    return true;
}

// ---------------------------------------------------------------- player 2's copy
void follow_parent() {
    const unsigned long parent = std::strtoul(env("WWHD_LOCAL_PARENT"), nullptr, 10);
    std::thread([parent] {
#ifdef _WIN32
        if (HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)parent)) WaitForSingleObject(h, INFINITE), CloseHandle(h);
#else
        while ((unsigned long)getppid() == parent) std::this_thread::sleep_for(std::chrono::milliseconds(500));
#endif
        LOG("[local co-op] player 1's game has closed: closing");
        hostui::post([] { hostui::quit(); });
    }).detach();
}

}  // namespace

void tick() {
    static bool done = false;
    if (done) return;
    done = true;
    if (second_copy()) {
        follow_parent();
        int layout = 0, slot = 0, screen = 0;
        if (plan::parse_place(env("WWHD_LOCAL_PLACE"), layout, slot, screen))
            hostui::post([=] { hostui::split_window(layout, slot, screen); });
        return;
    }
    // test aid WWHD_TEST_LOCAL_COOP=sidebyside|topbottom|screens: starts it without the button and without controllers
    if (const char* e = env("WWHD_TEST_LOCAL_COOP")) {
        const std::string name = e;
        const int layout = name == "topbottom" ? plan::kTopBottom : name == "screens" ? plan::kScreens : plan::kSideBySide;
        hostui::post([layout] {
            std::string why;
            if (!start(0, 0, layout, true, why)) LOG("[local co-op] not started: %s", why.c_str());
        });
    }
}

void draw() {
    ImGui::Separator();
    ImGui::TextUnformatted("Play on this computer");
    if (second_copy()) {
        ImGui::TextWrapped("This is player 2's game. Its save and settings are its own.");
        return;
    }
    if (g_running) {
        ImGui::TextWrapped("Player 2's game is running. To end, close it (or Settings > Quit Game there); closing this game closes it too.");
        return;
    }
    ImGui::TextWrapped("A second copy of the game for a second player on this computer, one controller each. It connects only "
                       "within this computer. Player 2 has its own save and settings, copied from yours the first time and kept "
                       "from then on. Sound comes from player 1's game.");
    static uint64_t pads[2] = {0, 0};
    static int layout = plan::kSideBySide;
    static bool fill = true;
    const auto list = input::controllers();
    const auto present = pad_choice::devices_of(list);
    for (int p = 0; p < 2; p++) {
        std::string preview = "Choose a controller";
        for (const auto& d : present)
            if (d.id == pads[p]) preview = pad_choice::label(d, present);
        if (ImGui::BeginCombo(p ? "Player 2's controller" : "Player 1's controller", preview.c_str())) {
            for (size_t i = 0; i < present.size(); i++) {
                const std::string name = pad_choice::label(present[i], present) + (list[i].held ? "  < pressed" : "") + "##" + std::to_string(i);
                if (ImGui::Selectable(name.c_str(), pads[p] == present[i].id)) pads[p] = present[i].id;
            }
            ImGui::EndCombo();
        }
    }
    ImGui::TextDisabled("Two identical controllers: player 2's game may ask to hold L + R on its controller.");
    ImGui::RadioButton("Side by side", &layout, plan::kSideBySide);
    ImGui::SameLine();
    ImGui::RadioButton("Top and bottom", &layout, plan::kTopBottom);
    ImGui::SameLine();
    ImGui::BeginDisabled(hostui::screen_count() < 2);
    ImGui::RadioButton("One per screen", &layout, plan::kScreens);
    ImGui::EndDisabled();
    ImGui::Checkbox("Fill the window (off: keep 16:9, with black bars)", &fill);
    const sync::Settings s = sync::settings();
    const bool connected = [&] {
        bool a = false, b = false;
        for (const auto& d : present) a |= d.id == pads[0], b |= d.id == pads[1];
        return a && b && pads[0] != pads[1];
    }();
    ImGui::BeginDisabled(!s.notice_ok || s.on || !connected);
    if (ImGui::Button("Play on this computer"))
        hostui::post([a = pads[0], b = pads[1], l = layout, f = fill] {
            std::string why;
            g_message = start(a, b, l, f, why) ? std::string() : "Not started: " + why;
        });
    ImGui::EndDisabled();
    if (!s.notice_ok) ImGui::TextDisabled("Accept the privacy notice first.");
    else if (s.on) ImGui::TextDisabled("Switch Online co-op off first.");
    else if (!connected) ImGui::TextDisabled("Choose two different controllers.");
    if (env("SteamDeck") || env("GAMESCOPE_WAYLAND_DISPLAY"))
        ImGui::TextWrapped("Steam Gaming Mode shows one window at a time: this is untested there and likely does not work. Use Desktop Mode.");
    if (!g_message.empty()) ImGui::TextWrapped("%s", g_message.c_str());
}

}  // namespace mods::coop::local
#endif
