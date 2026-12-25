// A manual save state slot in Settings > Saves (overlay.cpp): its name and details, and Rename, Save, Load.
// Kept free of the game so slot_row_ui_test drives it with real ImGui frames.
#pragma once
#include "imgui.h"
#include "imgui_internal.h"
#include <string>

namespace overlay::slot_row {

// The slot's own name on lines of its own, so that a narrow window still shows all of it, with the time, place
// and controller below; without a name just those. Wraps at the column's end.
inline void label(const std::string& name, const std::string& details) {
    ImGui::PushTextWrapPos(0.0f);
    if (!name.empty()) {
        ImGui::TextUnformatted(name.c_str(), name.c_str() + name.size());  // (never a format string or an ImGui label)
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    }
    ImGui::TextUnformatted(details.c_str(), details.c_str() + details.size());
    if (!name.empty()) ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
}

enum class Action { None, Rename, Save, Load };

// The buttons, inside the row's ImGui ID. Up and Down on a controller or keyboard never arrive at Rename, which can
// only be reached from its own row (Left from Save): they go where they went before there was a Rename, to Save, and
// from Load to the Load of a slot that has one (not to Save, where A would overwrite). `renamed`: Settings opens again
// after this slot's Rename, whose button is then selected instead of the page's first one, another slot's Save.
inline Action buttons(bool can_rename, bool can_load, bool renamed = false) {
    Action action = Action::None;
    const ImGuiID at = ImGui::GetCurrentContext()->NavId;
    const bool in_row = at && (at == ImGui::GetID("Rename") || at == ImGui::GetID("Save") || at == ImGui::GetID("Load"));
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, !in_row);
    ImGui::BeginDisabled(!can_rename);
    if (ImGui::Button("Rename")) action = Action::Rename;
    if (renamed) ImGui::SetItemDefaultFocus();
    ImGui::EndDisabled();
    ImGui::PopItemFlag();
    ImGui::SameLine();
    if (ImGui::Button("Save")) action = Action::Save;
    ImGui::SameLine();
    ImGui::BeginDisabled(!can_load);
    if (ImGui::Button("Load")) action = Action::Load;
    ImGui::EndDisabled();
    return action;
}

}  // namespace overlay::slot_row
