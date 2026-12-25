// SPDX-License-Identifier: MPL-2.0
// Settings > Display > Screen (HUD): the player's own HUD layout (hud_layout_parts.h; #937). One part at a time,
// so five parts don't fill the page. Included by overlay.cpp only.
#pragma once
#include <cmath>

#include "imgui.h"
#include "mods.h"
#include "hud_layout_parts.h"
#include "../overlay/hostui.h"

namespace mods::hudparts {

template <class Check, class Combo, class Help>
void draw_settings(Check&& check, Combo&& combo, Help&& help) {
    static int part = kHearts;
    combo("HUD part", &part, "Hearts\0Rupees\0Magic\0Buttons (A, B, X, Y, R, ZR)\0D-pad icons\0");
    help("Move, resize or hide this part of the game's HUD. Each part keeps its own settings.");
    const Place now = hud_part_place(part);
    auto apply = [](Place p) { hostui::post([p, at = part] { set_hud_part_place(at, p); }); };
    bool v;
    if (check("Always hide", now.hide, &v, true)) { Place p = now; p.hide = v; apply(p); }
    help("This part is never drawn, also in menus and talks and after the Show HUD shortcut. Hidden buttons "
         "still work.");
    if (now.hide) ImGui::BeginDisabled();
    // (half a percent at a time: about six pixels of the game's 1280)
    auto move = [&](const char* label, int value, int Place::*to, const char* about) {
        float percent = value * .1f;
        if (ImGui::SliderFloat(label, &percent, -100, 100, "%.1f%%", ImGuiSliderFlags_AlwaysClamp)) {
            Place p = now;
            p.*to = int(std::lround(percent * 2)) * 5;
            apply(p);
        }
        help(about);
    };
    move("Move left or right", now.x, &Place::x,
         "In shares of the screen's width: to the right is positive, 0% is the game's own place.");
    move("Move up or down", now.y, &Place::y,
         "In shares of the screen's height: down is positive, 0% is the game's own place.");
    float size = float(now.size);
    if (ImGui::SliderFloat("Part size", &size, kMinSize, kMaxSize, "%.0f%%", ImGuiSliderFlags_AlwaysClamp)) {
        Place p = now;
        p.size = int(std::lround(size));
        apply(p);
    }
    help("100% is the game's own size. The part grows from its corner at the screen's edge.");
    if (now.hide) ImGui::EndDisabled();
    if (ImGui::Button("Reset this part")) apply({});
    ImGui::SameLine();
    if (ImGui::Button("Reset all HUD parts"))
        hostui::post([] { for (int e = 0; e < kPartCount; e++) set_hud_part_place(e, {}); });
}

}  // namespace mods::hudparts
