// wwhd-gamepad HOST[:PORT]: this device as the Wii U GamePad of the game on HOST (issue #1082).
// A window: the GamePad picture (touch on it is the GamePad's), the pairing code on a number pad; the handheld's
// own controls and gyro (deck_hid.h) or an SDL gamepad.
#include "deck_hid.h"
#include "layout.h"
#include "link.h"
#include "pad_state.h"
#include "picture.h"
#include "samples.h"
#include "speaker.h"
#include "pairing_store.h"
#include "text.h"

#include <SDL3/SDL.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <optional>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

using namespace gamepad;
using remote_pad::Input;

namespace {

// an SDL gamepad's controls in the protocol's terms; nullopt without one
std::optional<Input> sdl_controls(SDL_Gamepad* g) {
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
    if (!g) return std::nullopt;
    auto axis = [&](SDL_GamepadAxis a) { return std::max(-1.0f, SDL_GetGamepadAxis(g, a) / 32767.0f); };
    Input in;
    in.controller = true;
    for (const auto& [b, bit] : kMap)
        if (SDL_GetGamepadButton(g, b)) in.buttons |= bit;
    in.lx = axis(SDL_GAMEPAD_AXIS_LEFTX);
    in.ly = -axis(SDL_GAMEPAD_AXIS_LEFTY);  // the protocol's +y is up
    in.rx = axis(SDL_GAMEPAD_AXIS_RIGHTX);
    in.ry = -axis(SDL_GAMEPAD_AXIS_RIGHTY);
    in.lt = std::max(0.0f, axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER));
    in.rt = std::max(0.0f, axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
    return in;
}

std::atomic<bool> g_quit{false};

bool pairing_state(Link::State s) {
    return s == Link::State::kEnterCode || s == Link::State::kWrongCode || s == Link::State::kNoCode ||
           s == Link::State::kChecking || s == Link::State::kUnanswered;
}

// what the link last said, for the window (written on the link's thread)
struct Status {
    std::mutex mu;
    Link::State state = Link::State::kConnecting;
    std::string text;
    int attempts = 0;
    uint64_t serial = 0;  // +1 per change
};

struct Screen {
    SDL_Renderer* r;
    float w = 0, h = 0;
    void color(uint8_t cr, uint8_t cg, uint8_t cb) { SDL_SetRenderDrawColor(r, cr, cg, cb, 255); }
    void fill(const Rect& a) {
        const SDL_FRect f{a.x, a.y, a.w, a.h};
        SDL_RenderFillRect(r, &f);
    }
    void frame(const Rect& a) {
        const SDL_FRect f{a.x, a.y, a.w, a.h};
        SDL_RenderRect(r, &f);
    }
    // SDL's 8 x 8 debug font at `scale`, wrapped to `width` pixels; returns the height used
    float text(float x, float y, const std::string& s, float scale, float width) {
        const size_t per_line = std::max<size_t>(1, size_t(width / (8 * scale)));
        float dy = 0;
        size_t i = 0;
        SDL_SetRenderScale(r, scale, scale);
        while (i < s.size()) {
            size_t n = std::min(per_line, s.size() - i);
            if (i + n < s.size()) {
                const size_t sp = s.rfind(' ', i + n);
                if (sp != std::string::npos && sp > i) n = sp - i;
            }
            SDL_RenderDebugText(r, x / scale, (y + dy) / scale, s.substr(i, n).c_str());
            dy += 10 * scale;
            i += n;
            while (i < s.size() && s[i] == ' ') i++;
        }
        SDL_SetRenderScale(r, 1, 1);
        return dy;
    }
    void centred(const Rect& a, const std::string& s, float scale) {
        const float tw = float(s.size()) * 8 * scale;
        text(a.x + (a.w - tw) / 2, a.y + (a.h - 8 * scale) / 2, s, scale, tw + 8 * scale);
    }
};

}  // namespace

int main(int argc, char** argv) {
    bool windowed = false, sound = true;
    const char* target = nullptr;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--windowed")) windowed = true;
        else if (!strcmp(argv[i], "--no-sound")) sound = false;
        else if (!target && argv[i][0] != '-') target = argv[i];
        else target = nullptr, i = argc;
    }
    if (!target) {
        fprintf(stderr, "usage: wwhd-gamepad [--windowed] [--no-sound] HOST[:PORT]\n"
                        "  this device as the Wii U GamePad of the game on HOST, with Settings > Controls > Phone GamePad on\n"
                        "  --no-sound: the GamePad speaker stays on the computer\n");
        return 2;
    }
    Address to;
    if (!parse_address(target, to)) {
        fprintf(stderr, "not an address: %s\n", target);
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
    o.label = target;
    if (!PairingStore::valid_label(o.label)) o.label = to.host;
    if (!store.load(&error) || !store.id(&o.id, &error)) {
        fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    if (const auto t = store.token(o.label)) o.token = *t;
    char host[256] = {};
    gethostname(host, sizeof host - 1);
    o.device = printable(host, remote_pad::kMaxName);

    PadState pad;
    Link* live = nullptr;  // set once the link exists; the deck's thread starts before it
    std::atomic<bool> link_ready{false};
    DeckHid deck;
    std::string why;
    bool handheld = false;
    if (deck.open([&](const DeckReport& r, uint64_t t) {
            if (pad.deck(r, t) && link_ready) live->input_changed();
        }, [&] {
            pad.deck_lost();
            if (link_ready) live->input_changed();
            printf("handheld controls lost: looking for them again\n");
            fflush(stdout);
        }, &why)) {
        pad.set_deck_device(deck.name(), true);  // InputPlumber's 12FD (deck_hid.h)
        handheld = true;
        printf("controls and gyro: %s\n", deck.name().c_str());
    } else {
        // without InputPlumber, Steam's virtual pad is the handheld's controls under Steam Input (no gyro)
        SDL_SetHint("SDL_GAMECONTROLLER_ALLOW_STEAM_VIRTUAL_GAMEPAD", "1");  // (no SDL_HINT_ name for it)
        printf("no handheld controls (%s): an SDL gamepad, no gyro\n", why.c_str());
    }
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");  // a finger is a finger, not also a mouse
    if (!SDL_Init(SDL_INIT_GAMEPAD | SDL_INIT_VIDEO)) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Window* window = SDL_CreateWindow("Wii U GamePad", 1280, 800, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                                                                          (windowed ? 0 : SDL_WINDOW_FULLSCREEN));
    SDL_Renderer* renderer = window ? SDL_CreateRenderer(window, nullptr) : nullptr;
    if (!renderer) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetRenderVSync(renderer, 1);
    const bool mouse = mouse_touches(handheld, getenv("GAMESCOPE_WAYLAND_DISPLAY") != nullptr);
    if (!mouse) SDL_HideCursor();  // Steam's desktop layout would move it with a stick

    // the picture: frames to the decoder's thread; one it cannot decode asks the game for a keyframe
    std::atomic<Link*> picture_link{nullptr};
    PictureFeed picture([&] {
        if (Link* l = picture_link.load()) l->request_keyframe();
    });
    std::string no_picture;
    const bool with_picture = picture.start(&no_picture);
    printf("%s%s\n", with_picture ? "picture: FFmpeg's H.264 decoder" : "no picture: ", no_picture.c_str());

    // the GamePad speaker: asked for only when this device can play it, else the computer keeps it
    Speaker speaker;
    std::string no_sound = "--no-sound";
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "256");  // the jitter buffer holds the slack, not the device
    bool with_sound = false;
    if (sound && !SDL_InitSubSystem(SDL_INIT_AUDIO)) no_sound = SDL_GetError();
    else if (sound) with_sound = speaker.open(&no_sound);
    printf("%s%s\n", with_sound ? "sound: the GamePad speaker plays here" : "sound on the computer: ", with_sound ? "" : no_sound.c_str());

    Status status;
    Link link({[&](Link::State s, const std::string& text, int attempts) {
                   std::lock_guard lk(status.mu);
                   status.state = s;
                   status.text = text;
                   status.attempts = attempts;
                   status.serial++;
                   printf("%s: %s\n", Link::state_name(s), pairing_state(s) ? pairing_text(s, text, attempts).c_str() : text.c_str());
                   fflush(stdout);
               },
               [&](const std::string& label, const remote_pad::Bytes16& token) {
                   std::string e;
                   if (!store.set_token(label, token, &e)) fprintf(stderr, "the pairing is not kept: %s\n", e.c_str());
               }},
              &pad, with_picture ? &picture : nullptr, with_sound ? &speaker : nullptr);
    picture_link = &link;
    live = &link;
    link_ready = true;
    link.connect(o);

    Screen scr{renderer};
    CodeEntry entry;
    uint64_t seen = 0;
    Link::State state = Link::State::kConnecting;
    std::string state_text;
    int attempts = 0;
    SDL_Gamepad* g = nullptr;
    std::optional<SDL_FingerID> finger;
    SDL_Texture* texture = nullptr;
    int tex_w = 0, tex_h = 0;
    uint64_t picture_serial = 0;
    Picture pic;
    bool have_picture = false;
    // every 5 s while pictures come: how many, how long decoding took after a frame's last piece, and how old a
    // picture is (the computer's clock when it drew it, to this device's when the window takes it)
    Samples ready, age;
    int shown = 0;
    uint64_t stats_at = remote_pad::clock_ns();
    Speaker::Stats heard;
    bool mouse_down = false;
    float dot_x = -1, dot_y = -1;
    while (!g_quit) {
        {
            std::lock_guard lk(status.mu);
            if (status.serial != seen) {
                seen = status.serial;
                state = status.state;
                state_text = status.text;
                attempts = status.attempts;
                if (state == Link::State::kEnterCode || state == Link::State::kWrongCode || state == Link::State::kUnanswered ||
                    state == Link::State::kNoCode)
                    entry.clear();
            }
        }
        int ow = 0, oh = 0;
        SDL_GetCurrentRenderOutputSize(renderer, &ow, &oh);
        scr.w = float(ow);
        scr.h = float(oh);
        const float ui = std::max(1.0f, scr.h / 400);  // text scale: 2 at 800 pixels high
        const float bar = have_picture ? 0 : 20 * ui;  // the picture gets the whole screen; the status line is for the rest
        const Rect area = fit_gamepad(scr.w, scr.h, bar);
        const bool pairing = pairing_state(state);
        Keypad keypad;
        {
            const float kw = std::min(area.w * 0.5f, area.h * 0.6f);
            keypad.area = {area.x + (area.w - kw) / 2, area.y + area.h * 0.32f, kw, area.h * 0.64f};
        }
        // a finger or the mouse at (x, y): down, moved or let go
        auto pointer = [&](int phase, float x, float y) {
            if (phase == 2) {  // let go in any state: a finger held while the state changed is not left down
                pad.touch(false, 0, 0);
                dot_x = dot_y = -1;
                link.input_changed();
                return;
            }
            if (pairing) {
                if (phase != 0) return;
                const int k = keypad.hit(x, y);
                if (k == Keypad::kNewCode) {
                    if (state == Link::State::kNoCode) link.request_new_code();
                } else if (k >= 0 && entry.press(k)) {
                    link.submit_code(uint32_t(std::stoul(entry.digits)));
                }
                return;
            }
            if (state == Link::State::kFailed) {
                if (phase == 0) link.connect(o);  // try again
                return;
            }
            float tx, ty;
            to_gamepad(area, x, y, &tx, &ty);
            pad.touch(true, tx, ty);
            dot_x = area.x + tx * area.w;
            dot_y = area.y + ty * area.h;
            link.input_changed();
        };
        SDL_Event e;
        bool controls = false;
        while (SDL_PollEvent(&e)) {
            SDL_ConvertEventToRenderCoordinates(renderer, &e);
            switch (e.type) {
            case SDL_EVENT_QUIT: g_quit = true; break;
            case SDL_EVENT_KEY_DOWN:
                // no key quits: in Desktop Mode Steam's desktop layout types Escape for B. The window's close
                // (Steam's Exit game in Game Mode) quits.
                if (pairing && e.key.key >= SDLK_0 && e.key.key <= SDLK_9) {
                    const int k = e.key.key == SDLK_0 ? Keypad::kZero : int(e.key.key - SDLK_1);
                    if (entry.press(k)) link.submit_code(uint32_t(std::stoul(entry.digits)));
                } else if (pairing && e.key.key == SDLK_BACKSPACE) entry.press(Keypad::kDelete);
                break;
            case SDL_EVENT_FINGER_DOWN:
                // the first finger on the area is the GamePad's touch; one that lands outside it is ignored
                if (!finger && (pairing || state == Link::State::kFailed || area.contains(e.tfinger.x, e.tfinger.y))) {
                    finger = e.tfinger.fingerID;
                    pointer(0, e.tfinger.x, e.tfinger.y);
                }
                break;
            case SDL_EVENT_FINGER_MOTION:
                if (finger == e.tfinger.fingerID) pointer(1, e.tfinger.x, e.tfinger.y);
                break;
            case SDL_EVENT_FINGER_UP:
            case SDL_EVENT_FINGER_CANCELED:
                if (finger == e.tfinger.fingerID) {
                    finger.reset();
                    pointer(2, e.tfinger.x, e.tfinger.y);
                }
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
                if (mouse && e.button.which != SDL_TOUCH_MOUSEID && e.button.button == SDL_BUTTON_LEFT &&
                    (pairing || state == Link::State::kFailed || area.contains(e.button.x, e.button.y))) {
                    mouse_down = true;
                    pointer(0, e.button.x, e.button.y);
                }
                break;
            case SDL_EVENT_MOUSE_MOTION:
                if (mouse_down && e.motion.which != SDL_TOUCH_MOUSEID) pointer(1, e.motion.x, e.motion.y);
                break;
            case SDL_EVENT_MOUSE_BUTTON_UP:
                if (mouse_down && e.button.button == SDL_BUTTON_LEFT) {
                    mouse_down = false;
                    pointer(2, e.button.x, e.button.y);
                }
                break;
            case SDL_EVENT_GAMEPAD_ADDED:
                if (!g) g = SDL_OpenGamepad(e.gdevice.which);
                controls = true;
                break;
            case SDL_EVENT_GAMEPAD_REMOVED:
                if (g && SDL_GetGamepadID(g) == e.gdevice.which) {
                    SDL_CloseGamepad(g);
                    g = nullptr;
                }
                controls = true;
                break;
            case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            case SDL_EVENT_GAMEPAD_BUTTON_UP:
                controls = true;
                if (state == Link::State::kFailed && e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) link.connect(o);
                break;
            default: break;
            }
        }
        if (controls) {
            const char* n = g ? SDL_GetGamepadName(g) : nullptr;
            pad.sdl(sdl_controls(g), printable(n ? n : "Controller", remote_pad::kMaxName));
            link.input_changed();
        }

        if (with_picture && picture.latest(&picture_serial, &pic)) {
            if (!texture || tex_w != pic.width || tex_h != pic.height) {
                if (texture) SDL_DestroyTexture(texture);
                texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_IYUV, SDL_TEXTUREACCESS_STREAMING, pic.width, pic.height);
                tex_w = pic.width;
                tex_h = pic.height;
            }
            if (texture)
                SDL_UpdateYUVTexture(texture, nullptr, pic.plane[0].data(), pic.pitch[0], pic.plane[1].data(), pic.pitch[1],
                                     pic.plane[2].data(), pic.pitch[2]);
            have_picture = texture != nullptr;
            shown++;
            ready.add(int64_t(pic.decoded_ns - pic.arrived_ns));
            if (const auto off = link.computer_clock_offset())
                age.add(int64_t(remote_pad::clock_ns()) + *off - int64_t(pic.time_ns));
        }
        if (const uint64_t t = remote_pad::clock_ns(); t - stats_at >= 5'000'000'000ULL) {
            if (shown > 0) {
                printf("picture: %.1f fps; decoded %s after the last piece; age %s\n", shown * 1e9 / double(t - stats_at),
                       ready.drain({50, 95}).c_str(), age.drain({50, 95}).c_str());
                fflush(stdout);
            }
            if (const auto now = speaker.stats(); with_sound && now.played != heard.played) {
                printf("sound: %.1f s played, %d underruns, %d trims, %.0f ms waiting\n", double(now.played - heard.played) / JitterBuffer::kRate,
                       now.underruns - heard.underruns, now.trims - heard.trims, now.buffered * 1000.0 / JitterBuffer::kRate);
                fflush(stdout);
                heard = now;
            }
            shown = 0;
            stats_at = t;
        }
        if (state != Link::State::kConnected) have_picture = false;  // a picture from before is not the game's now

        scr.color(0, 0, 0);
        SDL_RenderClear(renderer);
        const std::string top = state == Link::State::kConnected ? "Connected: " + state_text
                              : state == Link::State::kLost ? "Lost " + state_text + ", reconnecting"
                              : state == Link::State::kConnecting ? "Connecting to " + state_text
                              : pairing ? "Pairing with " + o.label : "Not connected";
        scr.color(200, 200, 200);
        if (bar > 0) scr.text(4 * ui, 4 * ui, top, ui, scr.w - 8 * ui);
        if (pairing) {
            scr.color(235, 235, 235);
            const float used = scr.text(area.x, area.y + 4 * ui, pairing_text(state, state_text, attempts), ui * 1.5f, area.w);
            std::string shown;
            for (size_t i = 0; i < 6; i++) shown += i < entry.digits.size() ? entry.digits[i] : '_', shown += ' ';
            scr.centred({area.x, area.y + used + 8 * ui, area.w, 24 * ui}, shown, ui * 2.5f);
            for (int k = 0; k < Keypad::kKeys; k++) {
                const bool off = k == Keypad::kNewCode && state != Link::State::kNoCode;
                scr.color(off ? 30 : 55, off ? 30 : 60, off ? 30 : 70);
                scr.fill(keypad.key(k));
                scr.color(off ? 90 : 240, off ? 90 : 240, off ? 90 : 240);
                scr.centred(keypad.key(k), Keypad::label(k), ui * (k == Keypad::kDelete || k == Keypad::kNewCode ? 1.2f : 2.5f));
            }
        } else if (state == Link::State::kFailed) {
            scr.color(240, 200, 200);
            const float used = scr.text(area.x, area.y + area.h / 3, state_text, ui * 1.5f, area.w);
            scr.color(200, 200, 200);
            scr.text(area.x, area.y + area.h / 3 + used + 12 * ui, "Tap, or press a button, to try again.", ui, area.w);
        } else {
            if (have_picture) {
                const SDL_FRect dst{area.x, area.y, area.w, area.h};
                SDL_RenderTexture(renderer, texture, nullptr, &dst);
            } else {
                scr.color(24, 28, 34);
                scr.fill(area);
                scr.color(80, 90, 100);
                scr.frame(area);
                scr.color(140, 150, 160);
                scr.centred({area.x, area.y + area.h / 2 - 20 * ui, area.w, 16 * ui}, "GamePad screen: touch here", ui * 1.5f);
                scr.centred({area.x, area.y + area.h / 2 + 4 * ui, area.w, 16 * ui},
                            with_picture ? "(waiting for the picture)" : "No picture: " + no_picture, ui);
            }
            if (dot_x >= 0) {
                scr.color(120, 200, 255);
                scr.fill({dot_x - 6 * ui, dot_y - 6 * ui, 12 * ui, 12 * ui});
            }
        }
        SDL_RenderPresent(renderer);
    }
    deck.close();  // (before the link: its thread calls the link)
    link.disconnect();
    picture.stop();  // (before the link is destroyed: a frame it refuses asks the link for a keyframe)
    speaker.close();  // (before SDL_Quit)
    if (g) SDL_CloseGamepad(g);
    if (texture) SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
