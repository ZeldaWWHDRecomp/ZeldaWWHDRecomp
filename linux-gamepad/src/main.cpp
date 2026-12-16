// wwhd-gamepad HOST[:PORT]: this device as the Wii U GamePad of the game on HOST (issue #1082).
// For now the controls of an SDL gamepad, and the pairing code typed in the terminal.
#include "link.h"
#include "pairing_store.h"
#include "text.h"

#include <SDL3/SDL.h>
#include <poll.h>
#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

using namespace gamepad;
using remote_pad::Input;

namespace {

// the latest controls, written by the main thread, read by the link's
struct SdlPad : Link::Source {
    std::mutex mu;
    Input now;
    std::string name;
    void read(Input& in) override {
        std::lock_guard lk(mu);
        const auto seq = in.seq;
        const auto t = in.time_ns;
        in = now;
        in.seq = seq;
        in.time_ns = t;
    }
    remote_pad::ControllerInfo info() override {
        std::lock_guard lk(mu);
        if (name.empty()) return {};
        // no vendor: a Nintendo one would make the game swap the faces (android-gamepad PadState.java)
        return {name, "", "", {"Button A", "Button B", "Button X", "Button Y"}};
    }
    void update(SDL_Gamepad* g) {
        static constexpr std::pair<SDL_GamepadButton, uint32_t> kMap[] = {
            {SDL_GAMEPAD_BUTTON_SOUTH, remote_pad::kA}, {SDL_GAMEPAD_BUTTON_EAST, remote_pad::kB},
            {SDL_GAMEPAD_BUTTON_WEST, remote_pad::kX}, {SDL_GAMEPAD_BUTTON_NORTH, remote_pad::kY},
            {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, remote_pad::kLB}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, remote_pad::kRB},
            {SDL_GAMEPAD_BUTTON_LEFT_STICK, remote_pad::kL3}, {SDL_GAMEPAD_BUTTON_RIGHT_STICK, remote_pad::kR3},
            {SDL_GAMEPAD_BUTTON_START, remote_pad::kMenu}, {SDL_GAMEPAD_BUTTON_BACK, remote_pad::kOptions},
            {SDL_GAMEPAD_BUTTON_GUIDE, remote_pad::kHome}, {SDL_GAMEPAD_BUTTON_DPAD_UP, remote_pad::kDUp},
            {SDL_GAMEPAD_BUTTON_DPAD_DOWN, remote_pad::kDDown}, {SDL_GAMEPAD_BUTTON_DPAD_LEFT, remote_pad::kDLeft},
            {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, remote_pad::kDRight}, {SDL_GAMEPAD_BUTTON_MISC1, remote_pad::kCapture},
        };
        auto axis = [&](SDL_GamepadAxis a) { return SDL_GetGamepadAxis(g, a) / 32767.0f; };
        std::lock_guard lk(mu);
        now = {};
        if (!g) { name.clear(); return; }
        name = printable(SDL_GetGamepadName(g) ? SDL_GetGamepadName(g) : "Controller", remote_pad::kMaxName);
        now.controller = true;
        for (const auto& [b, bit] : kMap)
            if (SDL_GetGamepadButton(g, b)) now.buttons |= bit;
        now.lx = axis(SDL_GAMEPAD_AXIS_LEFTX);
        now.ly = -axis(SDL_GAMEPAD_AXIS_LEFTY);  // the protocol's +y is up
        now.rx = axis(SDL_GAMEPAD_AXIS_RIGHTX);
        now.ry = -axis(SDL_GAMEPAD_AXIS_RIGHTY);
        now.lt = std::max(0.0f, axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER));
        now.rt = std::max(0.0f, axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
    }
};

std::atomic<bool> g_quit{false};

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2 || !strcmp(argv[1], "--help")) {
        fprintf(stderr, "usage: wwhd-gamepad HOST[:PORT]\n  the game on HOST with Settings > Controls > Phone GamePad on\n");
        return 2;
    }
    Address to;
    if (!parse_address(argv[1], to)) {
        fprintf(stderr, "not an address: %s\n", argv[1]);
        return 2;
    }
    const auto dir = PairingStore::default_dir();
    if (!dir) {
        fprintf(stderr, "HOME is not set: nowhere to keep the pairing\n");
        return 1;
    }
    PairingStore store(*dir);
    std::string error;
    Link::Options o;
    o.to = to;
    o.label = argv[1];
    if (!PairingStore::valid_label(o.label)) o.label = to.host;
    if (!store.load(&error) || !store.id(&o.id, &error)) {
        fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    if (const auto t = store.token(o.label)) o.token = *t;
    char host[256] = {};
    gethostname(host, sizeof host - 1);
    o.device = printable(host, remote_pad::kMaxName);

    // Steam's virtual pad is the handheld's controls under Steam Input
    SDL_SetHint("SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD", "1");  // (no SDL_HINT_ name for it)
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return 1;
    }
    SdlPad pad;
    std::mutex state_mu;
    Link::State state = Link::State::kConnecting;
    Link link({[&](Link::State s, const std::string& text, int attempts) {
                   {
                       std::lock_guard lk(state_mu);
                       state = s;
                   }
                   const bool pairing = s == Link::State::kEnterCode || s == Link::State::kWrongCode ||
                                        s == Link::State::kNoCode || s == Link::State::kChecking || s == Link::State::kUnanswered;
                   printf("%s\n", pairing ? pairing_text(s, text, attempts).c_str() : (std::string(Link::state_name(s)) + ": " + text).c_str());
                   if (s == Link::State::kEnterCode || s == Link::State::kWrongCode) printf("code> ");
                   if (s == Link::State::kNoCode) printf("press Enter for a new code> ");
                   if (s == Link::State::kFailed) g_quit = true;
                   fflush(stdout);
               },
               [&](const std::string& label, const remote_pad::Bytes16& token) {
                   std::string e;
                   if (!store.set_token(label, token, &e)) fprintf(stderr, "the pairing is not kept: %s\n", e.c_str());
               }},
              &pad);
    link.connect(o);

    SDL_Gamepad* g = nullptr;
    std::string line;
    while (!g_quit) {
        SDL_Event e;
        bool changed = false;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) g_quit = true;
            if (e.type == SDL_EVENT_GAMEPAD_ADDED && !g) g = SDL_OpenGamepad(e.gdevice.which);
            if (e.type == SDL_EVENT_GAMEPAD_REMOVED && g && SDL_GetGamepadID(g) == e.gdevice.which) {
                SDL_CloseGamepad(g);
                g = nullptr;
            }
            changed = changed || (e.type >= SDL_EVENT_GAMEPAD_AXIS_MOTION && e.type <= SDL_EVENT_GAMEPAD_REMOVED);
        }
        if (changed) {
            pad.update(g);
            link.input_changed();
        }
        pollfd in{STDIN_FILENO, POLLIN, 0};
        if (poll(&in, 1, 2) > 0 && (in.revents & POLLIN)) {
            char c;
            if (read(STDIN_FILENO, &c, 1) <= 0) { in.fd = -1; continue; }
            if (c != '\n') { line += c; continue; }
            Link::State s;
            {
                std::lock_guard lk(state_mu);
                s = state;
            }
            if (s == Link::State::kNoCode) link.request_new_code();
            else if (line.size() == 6 && line.find_first_not_of("0123456789") == std::string::npos) link.submit_code(uint32_t(std::stoul(line)));
            line.clear();
        }
    }
    link.disconnect();
    if (g) SDL_CloseGamepad(g);
    SDL_Quit();
    return 0;
}
