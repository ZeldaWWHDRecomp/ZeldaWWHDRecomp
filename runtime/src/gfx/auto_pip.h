// Host-only policy. The input describes the game's screen routing, never requests a game change.
#pragma once
#include <cstdint>
#include <array>
#include "guest_addr.h"
namespace gfx {
struct GamePadUiState {
    bool available = false;
    bool menu = false;
    bool off_tv = false;
    bool switching = false;
    bool baton = false; // Wind Waker conducting: the game lists the songs on the GamePad
    bool touch_menu = false; // a game menu on the GamePad's touch screen, in TV play or Off-TV Play
};
// Descriptors are data pointers in the running regional build, never canonical IDs.
// Map every entry separately: a regional map may split the descriptor range.
// TvMenu: a menu the game draws on the TV in TV play, with the GamePad showing something else: the warp chart of the
// Ballad of Gales (ToWarp / Warp: drawInputScreens 02716494 draws the warp buttons on the TV, drawOverlayScreens
// 02716DA4 leaves the menus off the GamePad, which keeps the song guide). No picture-in-picture there (#1047); in
// Off-TV Play the GamePad shows that TV picture, so it still counts as a touch menu.
enum class GamePadSceneKind { Unknown, Other, Menu, Switch, Baton, TvMenu };
inline GamePadSceneKind gamepad_scene_kind(uint32_t descriptor) {
    struct Entry { uint32_t descriptor; GamePadSceneKind kind; };
    static const std::array<Entry, 54> states = {{
        {GD(0x1049EBD4), GamePadSceneKind::Other},
        {GD(0x1049EC00), GamePadSceneKind::Other},
        {GD(0x1049EC2C), GamePadSceneKind::Other},
        {GD(0x1049EC58), GamePadSceneKind::Other},
        {GD(0x1049EC84), GamePadSceneKind::Menu},
        {GD(0x1049ECB0), GamePadSceneKind::Menu},
        {GD(0x1049ECDC), GamePadSceneKind::Menu},
        {GD(0x1049ED08), GamePadSceneKind::Menu},
        {GD(0x1049ED34), GamePadSceneKind::Menu},
        {GD(0x1049ED60), GamePadSceneKind::Menu},
        {GD(0x1049ED8C), GamePadSceneKind::Menu},
        {GD(0x1049EDB8), GamePadSceneKind::Baton}, // Wind Waker song list opening
        {GD(0x1049EDE4), GamePadSceneKind::Baton}, // Wind Waker song list
        {GD(0x1049EE10), GamePadSceneKind::Menu},
        {GD(0x1049EE3C), GamePadSceneKind::Menu},
        {GD(0x1049EE68), GamePadSceneKind::Other},
        {GD(0x1049EE94), GamePadSceneKind::Other},
        {GD(0x1049EEC0), GamePadSceneKind::Other},
        {GD(0x1049EEEC), GamePadSceneKind::TvMenu}, // ToWarp: Ballad of Gales warp chart opening
        {GD(0x1049EF18), GamePadSceneKind::TvMenu}, // Warp: the warp chart
        {GD(0x1049EF44), GamePadSceneKind::Menu},
        {GD(0x1049EF70), GamePadSceneKind::Menu},
        {GD(0x1049EF9C), GamePadSceneKind::Menu},
        {GD(0x1049EFC8), GamePadSceneKind::Menu},
        {GD(0x1049EFF4), GamePadSceneKind::Menu},
        {GD(0x1049F020), GamePadSceneKind::Menu},
        {GD(0x1049F04C), GamePadSceneKind::Menu},
        {GD(0x1049F078), GamePadSceneKind::Menu},
        {GD(0x1049F0A4), GamePadSceneKind::Menu},
        {GD(0x1049F0D0), GamePadSceneKind::Menu},
        {GD(0x1049F0FC), GamePadSceneKind::Menu},
        {GD(0x1049F128), GamePadSceneKind::Other},
        {GD(0x1049F154), GamePadSceneKind::Other},
        {GD(0x1049F180), GamePadSceneKind::Other},
        {GD(0x1049F1AC), GamePadSceneKind::Other},
        {GD(0x1049F1D8), GamePadSceneKind::Menu},
        {GD(0x1049F204), GamePadSceneKind::Menu},
        {GD(0x1049F230), GamePadSceneKind::Other},
        {GD(0x1049F25C), GamePadSceneKind::Other},
        {GD(0x1049F288), GamePadSceneKind::Menu},
        {GD(0x1049F2B4), GamePadSceneKind::Menu},
        {GD(0x1049F2E0), GamePadSceneKind::Menu},
        {GD(0x1049F30C), GamePadSceneKind::Menu},
        {GD(0x1049F338), GamePadSceneKind::Menu},
        {GD(0x1049F364), GamePadSceneKind::Other},
        {GD(0x1049F390), GamePadSceneKind::Other},
        {GD(0x1049F3BC), GamePadSceneKind::Other},
        {GD(0x1049F3E8), GamePadSceneKind::Other},
        {GD(0x1049F414), GamePadSceneKind::Other},
        {GD(0x1049F440), GamePadSceneKind::Other},
        {GD(0x1049F46C), GamePadSceneKind::Other},
        {GD(0x1049F498), GamePadSceneKind::Switch},
        {GD(0x1049F4C4), GamePadSceneKind::Switch},
        {GD(0x1049F4F0), GamePadSceneKind::Switch},
    }};
    for (const auto& entry : states)
        if (entry.descriptor == descriptor) return entry.kind;
    return GamePadSceneKind::Unknown;
}
// Game Over reuses the save/options window with routing 4: the TV shows it (the GamePad is black).
inline bool gameover_save_window(uint32_t descriptor, uint32_t routing) {
    return routing == 4 && (descriptor == GD(0x1049ED08) || descriptor == GD(0x1049ED34));
}
inline bool gamepad_menu_state(uint32_t descriptor, uint32_t routing, uint32_t controller, bool bag_open = false) {
    // 2 routes the pause/menu overlay to DRC; 4 also occurs during ordinary cutscenes.
    if (gameover_save_window(descriptor, routing)) return false;  // the TV shows it: no picture-in-picture
    return controller == 1 && (routing == 2 || bag_open || gamepad_scene_kind(descriptor) == GamePadSceneKind::Menu);
}
// A game menu on the GamePad's touch screen (the item menu with its drags onto X / Y / R, the map, the bottles...),
// in TV play (1) or in Off-TV Play (2), where the GamePad picture is the only one: the menus gamepad_menu_state
// finds in TV play. One screen mode's touches and clicks on that picture ask it (one_screen.h).
// An open bag window counts only in TV play, where the GamePad shows the item screen through play. In Off-TV Play the
// game shows its item screen only in its menu state (the scene's state machine), and the bag selector stays where it
// was when the menu is left from inside a bag (only requestOutAll and finishSaveWindow put it back): a stale bag there
// held the mouse camera as if a menu were open (#958).
inline bool gamepad_touch_menu_state(uint32_t descriptor, uint32_t routing, uint32_t controller, bool bag_open = false) {
    return (controller == 1 || controller == 2) && (gamepad_menu_state(descriptor, routing, 1, bag_open && controller == 1) ||
        (controller == 2 && gamepad_scene_kind(descriptor) == GamePadSceneKind::TvMenu));
}
// Wind Waker: the metronome flag is on while Link conducts, the scene's song-list states
// while the GamePad shows the songs (they open a few frames after the flag and close after it).
// With the Pro Controller (0) the GamePad is not used; Off-TV (2) already shows it full size.
inline bool gamepad_baton_state(uint32_t descriptor, bool metronome, uint32_t controller) {
    return controller == 1 && (metronome || gamepad_scene_kind(descriptor) == GamePadSceneKind::Baton);
}
inline bool gamepad_switch_state(uint32_t descriptor) {
    return gamepad_scene_kind(descriptor) == GamePadSceneKind::Switch;
}
// Display > GamePad screen > Song list while conducting (#694): with Show (song_list, the default) the song list
// opens picture-in-picture like a menu; with Hide only the menus do, and the PiP shortcut peeks at the song list
// (peek): shown until the shortcut hides it again or Link stops conducting. A pin set before conducting stays a pin.
inline bool auto_pip_peek_lasts(GamePadUiState state) {
    return state.available && state.baton && !state.off_tv && !state.switching;
}
struct AutoPipDecision {
    double until = 0;
    void update(GamePadUiState state, double now, bool song_list = true) {
        if (!state.available || state.off_tv || state.switching) until = 0;
        else if (state.menu || (song_list && state.baton)) until = now + 0.25;
    }
    bool shown(GamePadUiState state, bool pin, double now, bool song_list = true, bool peek = false) const {
        return !state.off_tv && !state.switching &&
            (pin || (peek && auto_pip_peek_lasts(state)) ||
             (state.available && (state.menu || (song_list && state.baton) || now < until)));
    }
};
// The PiP shortcut in auto: the control's state (pinned or peeking) and what pressing it does. With Hide, a press
// while Link conducts and nothing is pinned starts a peek instead of a pin, so the picture does not stay up
// after the song; any press while pinned or peeking clears both.
struct AutoPipToggle { bool pin, peek; };
inline AutoPipToggle auto_pip_show(bool on, bool pin, GamePadUiState state, bool song_list) {
    if (!on) return {false, false};
    if (!song_list && !pin && auto_pip_peek_lasts(state)) return {false, true};
    return {true, false};
}
} // namespace gfx
