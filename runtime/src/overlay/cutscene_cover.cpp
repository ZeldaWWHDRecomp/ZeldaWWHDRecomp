// SPDX-License-Identifier: MPL-2.0
#include "cutscene_cover.h"

#include <cstdio>

#include "../mods/cutscene_race.h"
#include "../mods/cutscene_skip_host.h"
#include "extensions.h"
#include "imgui.h"

namespace overlay {
namespace {
void centred(ImDrawList* list, const char* text, float size, float x, float y, ImU32 colour) {
    const ImVec2 extent = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0, text);
    list->AddText(ImGui::GetFont(), size, ImVec2(x - extent.x / 2, y - extent.y / 2), colour, text);
}
bool draw(float w, float h) {
    const mods::CutsceneSkipView view = mods::cutscene_skip_view();
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    if (view.since_begin >= 0) {
        const int alpha = int(255 * mods::cutrace::cover(view.since_begin, view.since_end));
        list->AddRectFilled(ImVec2(0, 0), ImVec2(w, h), IM_COL32(0, 0, 0, alpha));
    }
    char skipping[32];
    std::snprintf(skipping, sizeof skipping, "Skipping  %u:%02u", view.scene_seconds / 60, view.scene_seconds % 60);
    if (!view.skipping && !view.hint) return false;
    // the plate at the bottom right fills while + is held
    const char* text = view.skipping ? skipping : "Hold + to skip";
    const float size = h * 0.032f, pad = size * 0.6f;
    const ImVec2 extent = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0, text);
    const ImVec2 to(w - size * 1.5f, h - size * 1.5f), from(to.x - extent.x - 2 * pad, to.y - extent.y - pad);
    list->AddRectFilled(from, to, IM_COL32(0, 0, 0, 170), pad);
    if (view.hold > 0) {
        list->PushClipRect(from, ImVec2(from.x + (to.x - from.x) * view.hold, to.y), true);
        list->AddRectFilled(from, to, IM_COL32(255, 255, 255, 90), pad);
        list->PopClipRect();
    }
    centred(list, text, size, (from.x + to.x) / 2, (from.y + to.y) / 2, IM_COL32_WHITE);
    return false;
}
}  // namespace

void add_cutscene_cover() {
    ext::add_frame_layer({[](std::string& toast) {
                              const mods::CutsceneSkipView view = mods::cutscene_skip_view();
                              if (*view.notice) toast = view.notice;
                              return view.since_begin >= 0 || view.hint;
                          },
                          draw});
}
}  // namespace overlay
