// SPDX-License-Identifier: MPL-2.0
// Settings > Game > HUD: the player's own HUD layout (hud_layout_parts.h; #937). One part at a time,
// so five parts don't fill the page. Included by overlay.cpp only.
#pragma once
#include <cmath>

#include "imgui.h"
#include "mods.h"
#include "hud_layout_parts.h"
#include "../overlay/hostui.h"

namespace mods::hudparts {

inline bool any_part_changed() {
    for (int e = 0; e < kPartCount; e++)
        if (changed(hud_part_place(e))) return true;
    return false;
}
inline void reset_all_parts() {
    hostui::post([] { for (int e = 0; e < kPartCount; e++) set_hud_part_place(e, {}); });
}

// The controls, laid out by the caller (the old tabs and the Settings 2.0 rows differ):
// line(name, about, control(label))    one option; `label` is what its ImGui widget is to be called
// buttons(a, b)                        the two reset buttons; returns 1 or 2 for the one pressed, else 0
template <class Line, class Buttons>
void draw_settings(Line&& line, Buttons&& buttons) {
    static int part = kHearts;
    line("HUD part", "Move, resize or hide this part of the game's HUD. Each part keeps its own settings.",
         [](const char* label) {
             ImGui::Combo(label, &part, "Hearts\0Rupees\0Magic\0Buttons (A, B, X, Y, R, ZR)\0D-pad icons\0");
         });
    const Place now = hud_part_place(part);
    auto apply = [](Place p) { hostui::post([p, at = part] { set_hud_part_place(at, p); }); };
    line("Always hide",
         "This part is never drawn, also in menus and talks and after the Show HUD shortcut. Hidden buttons still work.",
         [&](const char* label) {
             bool v = now.hide;
             if (ImGui::Checkbox(label, &v)) { Place p = now; p.hide = v; apply(p); }
         });
    if (now.hide) ImGui::BeginDisabled();
    // (half a percent at a time: about six pixels of the game's 1280)
    auto move = [&](const char* name, int value, int Place::*to, const char* about) {
        line(name, about, [&](const char* label) {
            float percent = value * .1f;
            if (ImGui::SliderFloat(label, &percent, -100, 100, "%.1f%%", ImGuiSliderFlags_AlwaysClamp)) {
                Place p = now;
                p.*to = int(std::lround(percent * 2)) * 5;
                apply(p);
            }
        });
    };
    move("Move left or right", now.x, &Place::x,
         "In shares of the screen's width: to the right is positive, 0% is the game's own place.");
    move("Move up or down", now.y, &Place::y,
         "In shares of the screen's height: down is positive, 0% is the game's own place.");
    line("Part size", "100% is the game's own size. The part grows from its corner at the screen's edge.",
         [&](const char* label) {
             float size = float(now.size);
             if (ImGui::SliderFloat(label, &size, kMinSize, kMaxSize, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) {
                 Place p = now;
                 p.size = int(std::lround(size));
                 apply(p);
             }
         });
    if (now.hide) ImGui::EndDisabled();
    const int pressed = buttons("Reset this part", "Reset all HUD parts");
    if (pressed == 1) apply({});
    if (pressed == 2) reset_all_parts();
}

}  // namespace mods::hudparts
