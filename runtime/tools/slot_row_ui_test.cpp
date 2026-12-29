// The save state slots of Settings > Saves (overlay/slot_row.h) with a controller, real ImGui frames, no window:
//  - Up and Down between the slots, and into them from what is above and below, arrive at Save, never at Rename,
//    also from another row's Rename; Left from Save reaches Rename, and A there chooses it;
//  - from Load they stay on Load, as before there was a Rename, and go to Save where a slot has no Load;
//  - the page opened again after a Rename selects that slot's Rename, not the first slot's Save;
//  - an empty slot has no Rename or Load;
//  - the mouse reaches every button;
//  - a long name stays inside its column in a narrow window, whole, and "%" and "##" in it are just text.
#include "overlay/gamepad_nav.h"
#include "overlay/slot_row.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <string>

using namespace input_map;
using RowAction = overlay::slot_row::Action;
using Values = std::array<float, kPadCount>;

namespace {
constexpr int kSlots = 5;
struct Ui {
    overlay::GamepadNavigation nav;
    Values previous{};
    bool mouse = false;
    std::array<bool, kSlots + 1> used{false, true, true, true, true, true};
    std::array<std::string, kSlots + 1> names;
    int slot = 0;                 // the last action
    int renamed = 0;              // the page comes back from this slot's prompt
    RowAction action = RowAction::None;
    ImGuiID rename[kSlots + 1]{}, save[kSlots + 1]{}, load[kSlots + 1]{}, above = 0, below = 0;
    ImRect cell[kSlots + 1];      // where the name and details are, and the column they have
    float column[kSlots + 1]{};
    explicit Ui(ImVec2 size = {860, 620}) {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.DisplaySize = size;
        io.DeltaTime = 1.f / 60;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
        io.BackendFlags |= ImGuiBackendFlags_HasGamepad | ImGuiBackendFlags_RendererHasTextures;
    }
    ~Ui() { ImGui::DestroyContext(); }
    void frame(const Values& v) {  // the page as overlay.cpp's Saves tab builds it
        auto& io = ImGui::GetIO();
        nav.feed(io, v.data(), previous.data(), true, mouse);
        previous = v;
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("Settings", nullptr, ImGuiWindowFlags_NoDecoration);
        ImGui::BeginChild("page", ImVec2(0, 0), ImGuiChildFlags_NavFlattened);
        ImGui::TextUnformatted("Link's name: Link");
        ImGui::SameLine();
        ImGui::Button("Change...");
        above = ImGui::GetItemID();
        if (ImGui::BeginTable("slots", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("Slot", ImGuiTableColumnFlags_WidthFixed);
            ImGui::TableSetupColumn("Saved");
            ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed);
            for (int i = 1; i <= kSlots; i++) {
                ImGui::PushID(i);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::AlignTextToFramePadding();
                ImGui::Text("Slot %d", i);
                ImGui::TableNextColumn();
                column[i] = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
                ImGui::BeginGroup();
                overlay::slot_row::label(names[size_t(i)], "Oct 08 14:03:11  -  Windfall Island  -  Pro Controller");
                ImGui::EndGroup();
                cell[i] = ImRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
                ImGui::TableNextColumn();
                const RowAction a = overlay::slot_row::buttons(used[size_t(i)], used[size_t(i)], renamed == i);
                if (a != RowAction::None) slot = i, action = a;
                rename[i] = ImGui::GetID("Rename"), save[i] = ImGui::GetID("Save"), load[i] = ImGui::GetID("Load");
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        ImGui::Button("Last session");
        below = ImGui::GetItemID();
        ImGui::EndChild();
        ImGui::End();
        ImGui::Render();
    }
    void press(int input) {
        Values v{};
        v[size_t(input)] = 1;
        frame(v);
        for (int i = 0; i < 2; i++) frame(Values{});
    }
    ImGuiID at() const { return GImGui->NavId; }
    void focus(ImGuiID id) {  // walk there: each test starts from a known place
        for (int i = 0; i < 20 && at() != above; i++) press(kPadDUp);
        assert(at() == above);
        for (int i = 0; i < 20 && at() != id; i++) press(kPadDDown);
        assert(at() == id);
    }
};
}  // namespace

int main() {
    {  // down through the slots and back up: always Save
        Ui ui;
        for (int i = 0; i < 3; i++) ui.frame(Values{});
        ui.focus(ui.above);
        for (int i = 1; i <= kSlots; i++) {
            ui.press(kPadDDown);
            assert(ui.at() == ui.save[i]);
        }
        ui.press(kPadDDown);
        assert(ui.at() == ui.below);
        for (int i = kSlots; i >= 1; i--) {
            ui.press(kPadDUp);
            assert(ui.at() == ui.save[i]);
        }
        ui.press(kPadDUp);
        assert(ui.at() == ui.above);
    }
    {  // Rename is left of Save, Load right of it; from Rename, Down and Up go to the next slot's Save
        Ui ui;
        for (int i = 0; i < 3; i++) ui.frame(Values{});
        ui.focus(ui.save[2]);
        ui.press(kPadDRight);
        assert(ui.at() == ui.load[2]);
        ui.press(kPadDLeft);
        assert(ui.at() == ui.save[2]);
        ui.press(kPadDLeft);
        assert(ui.at() == ui.rename[2]);
        ui.press(kPadDDown);
        assert(ui.at() == ui.save[3]);
        ui.press(kPadDLeft);
        assert(ui.at() == ui.rename[3]);
        ui.press(kPadDUp);
        assert(ui.at() == ui.save[2]);
        ui.press(kPadDLeft);
        ui.press(kPadA);
        assert(ui.slot == 2 && ui.action == RowAction::Rename);
        ui.press(kPadDRight);
        ui.press(kPadA);
        assert(ui.slot == 2 && ui.action == RowAction::Save);
    }
    {  // from Load: the next slot's Load, and Save (never Rename) at an empty slot
        Ui ui;
        ui.used[4] = false;
        for (int i = 0; i < 3; i++) ui.frame(Values{});
        ui.focus(ui.save[1]);
        ui.press(kPadDRight);
        assert(ui.at() == ui.load[1]);
        ui.press(kPadDDown);
        assert(ui.at() == ui.load[2]);
        ui.press(kPadDDown);
        assert(ui.at() == ui.load[3]);
        ui.press(kPadDUp);
        assert(ui.at() == ui.load[2]);
        ui.press(kPadDDown);
        ui.press(kPadDDown);
        assert(ui.at() == ui.save[4]);
    }
    {  // back from the prompt (the window was gone meanwhile): the renamed slot is selected, for one frame's request
        Ui ui;
        for (int i = 0; i < 3; i++) ui.frame(Values{});
        for (int i = 0; i < 3; i++) ImGui::NewFrame(), ImGui::Render();
        ui.renamed = 4;
        ImGui::SetNextWindowFocus();
        ui.frame(Values{});
        ui.renamed = 0;
        ui.frame(Values{});
        assert(ui.at() == ui.rename[4]);
        ui.press(kPadDDown);
        assert(ui.at() == ui.save[5]);
    }
    {  // an empty slot: only Save
        Ui ui;
        ui.used[3] = false;
        for (int i = 0; i < 3; i++) ui.frame(Values{});
        ui.focus(ui.save[3]);
        ui.press(kPadDLeft);
        assert(ui.at() != ui.rename[3]);
        ui.focus(ui.save[3]);
        ui.press(kPadA);
        assert(ui.slot == 3 && ui.action == RowAction::Save);
    }
    {  // the mouse, with the selection elsewhere: Rename of any row (the buttons end at the right edge)
        Ui ui;
        ui.mouse = true;
        for (int i = 0; i < 3; i++) ui.frame(Values{});
        auto& io = ImGui::GetIO();
        const float x = ui.column[4] + ImGui::GetStyle().CellPadding.x * 2 + 12;
        io.AddMousePosEvent(x, ui.cell[4].Min.y + ImGui::GetFontSize() / 2);
        ui.frame(Values{});
        io.AddMouseButtonEvent(0, true);
        ui.frame(Values{});
        io.AddMouseButtonEvent(0, false);
        ui.frame(Values{});
        assert(ui.slot == 4 && ui.action == RowAction::Rename);
    }
    {  // a narrow window: the longest name wraps inside its column, and the details below it
        Ui ui({420, 400});
        ui.names[2] = std::string(32, 'W');
        ui.names[3] = "100% %s%n ##a";
        for (int i = 0; i < 4; i++) ui.frame(Values{});
        for (int i = 1; i <= kSlots; i++) assert(ui.cell[i].Max.x <= ui.column[i] + 1);
        assert(ui.cell[2].GetHeight() > ui.cell[1].GetHeight());
        assert(ui.cell[3].GetHeight() > ui.cell[1].GetHeight());
    }
    std::puts("save state slot rows: all tests passed");
}
