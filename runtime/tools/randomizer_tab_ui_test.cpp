// SPDX-License-Identifier: MPL-2.0
// Settings > Randomizer > The game the next start plays: the real page (overlay/randomizer_tab.cpp) in real ImGui
// frames over a temporary install folder; no window, no game files.
//  - Remove... on a game whose files are missing, on one never built and on one that is built, by mouse, keyboard and
//    controller: one press only asks; the question starts on Cancel; Esc, B and Cancel change nothing; Remove removes.
//  - The game as it is has no Remove..., the game being played has it disabled.
//  - Removing the game the next start plays chooses the game as it is again, and the page says so.
//  - Remove all whose files are missing.
// Built with WWHD_TEST_PHONE_GAMES it is the phone's list: its sizes, and its own records (a stand-in for
// AndroidGame.java) for the chosen game: choosing the game as it is and the game before, removing the chosen one, a refusal
// of the phone's setup, the question closed by Back.
// Optional argument: a folder for BMP pictures of the page.
#include "overlay/randomizer_tab.h"

#include "imgui.h"
#include "imgui_internal.h"
#include "mods/randomizer_remove.h"
#include "overlay/extensions.h"
#include "overlay/gamepad_nav.h"
#include "overlay/hostui.h"
#include "overlay/mobile_ui.h"
#include "overlay/popup.h"
#include "randomizer_identity.h"
#include "backends/imgui_impl_sdlrenderer3.h"
#include <SDL3/SDL.h>

#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <mutex>
#include <string>
#include <thread>
#ifdef WWHD_TEST_PHONE_GAMES
#include "platform/android_code_mods.h"
#endif

namespace fs = std::filesystem;

// ---- the game and the host around the page
#define A16 "aaaaaaaaaaaaaaaa"
#define PLAYED "1111111111111111"
extern "C" const char g_guest_build_title_id[] = "0005000010143599";  // a randomized game is played: PLAYED
extern "C" const char g_guest_build_rpx_sha256[] = PLAYED A16 A16 A16;
static std::string g_clipboard;
namespace hostui {
bool get(const char*, std::string&) { return false; }
void set(const char*, const std::string&) {}
void post(std::function<void()> fn) { fn(); }
void choose_file(const char*, const char*, bool, std::function<void(std::string)>) {}
void set_clipboard(const std::string& text) { g_clipboard = text; }
}  // namespace hostui
namespace mods::packages {
bool enable_after_code_rebuild(const std::string&, std::string&) { return true; }
}  // namespace mods::packages

namespace {
const std::string kPlayed = PLAYED, kBuilt = "2222222222222222", kUnbuilt = "3333333333333333", kMissing = "4444444444444444",
                  kMissing2 = "5555555555555555", kMissing3 = "6666666666666666", kNormal(64, 'b');
fs::path g_install;
void env(const char* key, const std::string& value) {
#ifdef _WIN32
    _putenv_s(key, value.c_str());
#else
    setenv(key, value.c_str(), 1);
#endif
}
void write(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}
std::string build_of(const std::string& id) { return id + std::string(48, 'c'); }
void make_build(const std::string& fp) {
    write(g_install / "code-builds" / fp.substr(0, 16) / "ready.json", "{\"fingerprint\": \"" + fp + "\", \"hooks\": false}");
    write(g_install / "code-builds" / fp.substr(0, 16) / "bin" / "wwhd", "exe");
}
std::string entry(const std::string& id, const char* hash, bool built) {
    return "{\"id\": \"" + id + "\", \"hash\": \"" + hash + "\", \"permalink\": \"LINK-" + id.substr(0, 4) +
           "\", \"seed\": \"Seed\", \"created\": \"2026-12-01 12:00:00\"" + (built ? ", \"builds\": {\"plain\": \"" + build_of(id) + "\"}" : "") + "}";
}
void make_install() {
    g_install = fs::temp_directory_path() / ("wwhd-rando-tab-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    write(g_install / "randomizer" / "seeds.json",
          "{\"format\": 1, \"playing\": \"" + kBuilt + "\", \"seeds\": [" + entry(kPlayed, "Salvatore Gohma Tetra", true) + ", " +
              entry(kBuilt, "Makar Beedle Outset", true) + ", " + entry(kUnbuilt, "Medli Forsaken Jabun", false) + ", " +
              entry(kMissing, "Valoo Windfall Orca", true) + ", " + entry(kMissing2, "Komali Dragon Roost", true) + ", " +
              entry(kMissing3, "Niko Pirate Ship", true) + "], \"vanilla_builds\": {\"plain\": \"" + kNormal + "\"}}");
    for (const auto& id : {kPlayed, kBuilt, kUnbuilt}) {
        write(g_install / "randomizer" / "seeds" / id / "out" / "code" / "cking.rpx", "randomized");
        for (int i = 0; i < 20; i++) write(g_install / "randomizer" / "seeds" / id / "out" / "content" / (std::to_string(i) + ".szs"), "x");
    }
    for (const auto& fp : {build_of(kPlayed), build_of(kBuilt), kNormal}) make_build(fp);
    write(g_install / "code-mods-active.json", "{\"state\": \"ready\", \"hooks\": false, \"fingerprint\": \"" + build_of(kBuilt) + "\", \"exe\": \"x\"}");
    write(g_install / ("save-randomizer-" + std::string(64, '2')) / "slot", "save");
    env("WWHD_INSTALL_DIR", g_install.string());
    env("WWHD_CODE_MODS", "0");
    env("WWHD_GUEST_BUILD_CONFIG", (g_install / "none.json").string());
}
bool listed(const std::string& id) {
    const auto v = mods::code::poll_build_json(g_install / "randomizer" / "seeds.json");
    assert(v);
    for (const auto& s : v->get("seeds").array)
        if (s.get("id").string() == id) return true;
    return false;
}
std::string chosen() { return mods::code::poll_build_json(g_install / "code-mods-active.json")->get("fingerprint").string(); }

#ifdef WWHD_TEST_PHONE_GAMES
// the phone's records (active.json, previous.json, normal.json), as RandomizedGames.java changes them
struct Phone {
    std::mutex mutex;
    std::string active = kBuilt, previous = kPlayed, refusal;
    int released = 0;
} g_phone;
#endif

using Values = std::array<float, input_map::kPadCount>;
struct Ui {
    SDL_Surface* surface;
    SDL_Renderer* renderer;
    overlay::GamepadNavigation nav;
    Values now{}, before{};
    bool mouse = true, back = false, b_used = false;
    std::function<void()> page;

    // dpi: a phone's screen of w x h pixels (Android's sizes); 0: a window at 2x
    Ui(int w, int h, float dpi = 0) {
        mobile_ui::Layout layout;
        if (dpi > 0) layout = mobile_ui::layout(dpi, dpi / 160, mobile_ui::kAutomatic, float(w), float(h));
        const float scale = dpi > 0 ? layout.scale : 2;
        surface = dpi > 0 ? SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32) : SDL_CreateSurface(w * 2, h * 2, SDL_PIXELFORMAT_RGBA32);
        renderer = SDL_CreateSoftwareRenderer(surface);
        assert(surface && renderer);
        SDL_SetRenderScale(renderer, scale, scale);
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
        io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
        io.DisplaySize = dpi > 0 ? ImVec2(w / scale, h / scale) : ImVec2(float(w), float(h));
        io.DisplayFramebufferScale = ImVec2(scale, scale);
        io.DeltaTime = 1.f / 60;
        // the overlay's style (overlay.cpp setup_style)
        ImGui::StyleColorsDark();
        ImGuiStyle& s = ImGui::GetStyle();
        s.WindowRounding = 10; s.ChildRounding = 6; s.FrameRounding = 5; s.PopupRounding = 6; s.GrabRounding = 5;
        s.WindowPadding = ImVec2(16, 14); s.FramePadding = ImVec2(9, 5); s.ItemSpacing = ImVec2(10, 7);
        s.WindowBorderSize = 1; s.FrameBorderSize = 1; s.WindowTitleAlign = ImVec2(0.5f, 0.5f);
        if (dpi > 0) mobile_ui::apply_touch_style(s, layout);
        s.Colors[ImGuiCol_WindowBg] = ImVec4(0.03f, 0.07f, 0.12f, 1.0f);
        s.Colors[ImGuiCol_PopupBg] = ImVec4(0.05f, 0.11f, 0.18f, 0.98f);
        s.Colors[ImGuiCol_TitleBgActive] = ImVec4(0.06f, 0.27f, 0.38f, 1.0f);
        s.Colors[ImGuiCol_FrameBg] = ImVec4(0.10f, 0.22f, 0.32f, 0.85f);
        s.Colors[ImGuiCol_Button] = ImVec4(0.12f, 0.36f, 0.48f, 0.90f);
        bool font = false;
        for (const char* f : {"/System/Library/Fonts/Supplemental/Arial.ttf", "C:/Windows/Fonts/arial.ttf",
                              "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf"})
            if (!font && fs::exists(f)) font = io.Fonts->AddFontFromFileTTF(f, 16) != nullptr;
        if (!font) io.Fonts->AddFontDefault();
        s.FontSizeBase = 16;
        assert(ImGui_ImplSDLRenderer3_Init(renderer));
        const int tab = overlay::ext::tab_index("randomizer");
        assert(tab >= 0);
        page = overlay::ext::tabs()[size_t(tab)].draw;
    }
    ~Ui() {
        ImGui_ImplSDLRenderer3_Shutdown();
        ImGui::DestroyContext();
        SDL_DestroyRenderer(renderer);
        SDL_DestroySurface(surface);
    }
    void frame() {
        ImGuiIO& io = ImGui::GetIO();
        nav.feed(io, now.data(), before.data(), true, mouse);
        overlay::popup::controller_nav() = (io.ConfigFlags & ImGuiConfigFlags_NavEnableGamepad) != 0;
        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("Wind Waker HD  -  Settings", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);
        ImGui::BeginChild("page", ImVec2(0, 0), ImGuiChildFlags_NavFlattened);
        overlay::popup::tab_back() = {back, false};  // as overlay.cpp for an added tab
        page();
        b_used = b_used || overlay::popup::tab_back().used;
        back = false;
        ImGui::EndChild();
        ImGui::End();
        ImGui::Render();
        before = now;
        if (ImVector<ImTextureData*>* textures = ImGui::GetDrawData()->Textures)
            for (ImTextureData* tex : *textures)
                if (tex->Status != ImTextureStatus_OK) ImGui_ImplSDLRenderer3_UpdateTexture(tex);
    }
    void frames(int n) { while (n--) frame(); }
    ImGuiWindow* page_window() {
        for (ImGuiWindow* w : ImGui::GetCurrentContext()->Windows)
            if (w->ParentWindow && !strncmp(w->Name, "Wind Waker HD", 13) && strstr(w->Name, "/page_")) return w;
        return nullptr;
    }
    ImGuiWindow* dialog() {
        for (const ImGuiPopupData& p : ImGui::GetCurrentContext()->OpenPopupStack)
            if (p.Window && strstr(p.Window->Name, "##rando_remove")) return p.Window;
        return nullptr;
    }
    ImGuiID row_button(const std::string& row, const char* label) { return ImHashStr(label, 0, ImHashStr(row.c_str(), 0, page_window()->ID)); }
    ImGuiID remove_button(const std::string& id) { return row_button(id, "Remove..."); }
    ImGuiID dialog_button(const char* label) { return ImHashStr(label, 0, dialog()->ID); }
    // the item under the mouse somewhere on the screen; false: it is nowhere, or disabled
    bool find(ImGuiID id, ImVec2& at) {
        ImGuiIO& io = ImGui::GetIO();
        mouse = true;
        for (float y = 4; y < io.DisplaySize.y; y += 9)
            for (float x = 40; x < io.DisplaySize.x - 8; x += 45) {
                io.AddMousePosEvent(x, y);
                frame();
                if (ImGui::GetCurrentContext()->HoveredId == id && !ImGui::GetCurrentContext()->HoveredIdIsDisabled) return at = ImVec2(x, y), true;
            }
        return false;
    }
    void click(ImGuiID id) {
        ImVec2 at;
        const bool found = find(id, at);
        assert(found);
        ImGuiIO& io = ImGui::GetIO();
        io.AddMouseButtonEvent(0, true); frame();
        io.AddMouseButtonEvent(0, false); frames(2);
    }
    void key(ImGuiKey k) {
        ImGuiIO& io = ImGui::GetIO();
        io.AddKeyEvent(k, true); frames(2);
        io.AddKeyEvent(k, false); frames(2);
    }
    void pad(int input) {
        mouse = false;
        now = Values{}; frames(2);
        now[size_t(input)] = 1; frames(2);
        now = Values{}; frames(2);
    }
    // the selection moved until it is on that item
    void pad_to(ImGuiID id, std::initializer_list<int> inputs) {
        for (int input : inputs)
            for (int i = 0; i < 20 && ImGui::GetCurrentContext()->NavId != id; i++) pad(input);
        assert(ImGui::GetCurrentContext()->NavId == id);
    }
    void key_to(ImGuiID id, std::initializer_list<ImGuiKey> keys) {
        for (ImGuiKey k : keys)
            for (int i = 0; i < 20 && ImGui::GetCurrentContext()->NavId != id; i++) key(k);
        assert(ImGui::GetCurrentContext()->NavId == id);
    }
    void scroll_down() {
        ImGui::SetScrollY(page_window(), page_window()->ScrollMax.y);
        frames(3);
    }
    void finish_removal(const std::string& id) {
        for (int i = 0; i < 5000 && listed(id); i++) { frame(); std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
        for (int i = 0; i < 20; i++) { frame(); std::this_thread::sleep_for(std::chrono::milliseconds(2)); }
        assert(!listed(id) && !fs::exists(g_install / "randomizer" / "seeds" / id));
    }
    void save(const char* dir, const char* what) {
        if (!dir) return;
        ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        frames(2);
        SDL_SetRenderDrawColor(renderer, 20, 23, 29, 255);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
        SDL_RenderPresent(renderer);
        fs::create_directories(dir);
        const bool saved = SDL_SaveBMP(surface, (fs::path(dir) / (std::string(what) + ".bmp")).string().c_str());
        assert(saved);
    }
};
}  // namespace

#ifdef WWHD_TEST_PHONE_GAMES
namespace host::android {
std::string randomizer_games() {
    std::lock_guard lock(g_phone.mutex);
    mods::json::Value v;
    v["storage"] = g_install.string();
    v["next"] = g_phone.active;
    v["playable"].type = mods::json::Value::Array;
    v["playable"].array.emplace_back("vanilla");
    if (!g_phone.previous.empty()) v["playable"].array.emplace_back(g_phone.previous);
    return mods::json::dump(v);
}
std::string randomizer_play(const std::string& which) {
    std::this_thread::sleep_for(std::chrono::milliseconds(30));  // (the build's checksum)
    std::lock_guard lock(g_phone.mutex);
    if (which != "vanilla" && which != g_phone.previous) return "That game has no build on the phone any more.";
    g_phone.previous = g_phone.active, g_phone.active = which;
    return {};
}
bool randomizer_release(const std::string& id, bool& normal_next, std::string& why) {
    std::lock_guard lock(g_phone.mutex);
    if (!g_phone.refusal.empty()) return why = g_phone.refusal, false;
    g_phone.released++;
    if (g_phone.active == id) g_phone.active = "vanilla", normal_next = true;
    if (g_phone.previous == id) g_phone.previous.clear();
    return true;
}
}  // namespace host::android

int main(int argc, char** argv) {
    const char* dir = argc > 1 ? argv[1] : nullptr;
    make_install();
    env("WWHD_INSTALL_DIR", "/system");  // as on a phone: above the app process's executable
    fs::remove(g_install / "code-mods-active.json");
    randomizer_tab::register_tab();
    auto active = [] { std::lock_guard lock(g_phone.mutex); return g_phone.active; };
    for (const bool upright : {false, true}) {
        Ui ui(upright ? 1080 : 2400, upright ? 2400 : 1080, 420);
        ui.frames(4);
        auto top = [&] { ImGui::SetScrollY(ui.page_window(), 0); ui.frames(3); };
        // a row of the list at a time fits beside the form: the page scrolled to the button
        auto scroll_to = [&](ImGuiID id) {
            ImVec2 at;
            for (top();; ImGui::SetScrollY(ui.page_window(), ui.page_window()->Scroll.y + 200), ui.frames(3)) {
                if (ui.find(id, at)) return true;
                if (ui.page_window()->Scroll.y >= ui.page_window()->ScrollMax.y) return false;
            }
        };
        auto settle = [&] { for (int i = 0; i < 60; i++) { ui.frame(); std::this_thread::sleep_for(std::chrono::milliseconds(2)); } };
        auto hit = [&](ImGuiID id) { const bool there = scroll_to(id); assert(there); ui.click(id); };
        if (upright) {  // (what the first pass left)
            ui.scroll_down();
            ui.save(dir, "phone-5-upright");
            hit(ui.remove_button(kUnbuilt));
            ui.save(dir, "phone-6-upright-question");
            const ImRect box = ui.dialog()->Rect();
            assert(box.Min.x >= 0 && box.Max.x <= ImGui::GetIO().DisplaySize.x + 0.5f);
            ui.click(ui.dialog_button("Cancel##remove"));
            break;
        }
        ui.save(dir, "phone-1-page");
        ui.scroll_down();
        ui.save(dir, "phone-2-list-end");
        assert(ImGui::GetStyle().FramePadding.y >= mobile_ui::kPhonePad);  // the rows' buttons: 48 dp
        assert(!scroll_to(ui.remove_button(kPlayed)));  // the game being played
        assert(!scroll_to(ui.row_button(kBuilt, "Play from the next start")));  // it is the next start's already

        // the game played now again from the next start, then the game as it is
        assert(active() == kBuilt);
        hit(ui.row_button(kPlayed, "Play from the next start"));
        settle();
        assert(active() == kPlayed);
        hit(ui.row_button(kBuilt, "Play from the next start"));
        settle();
        assert(active() == kBuilt);
        hit(ui.row_button("vanilla", "Play from the next start"));
        settle();
        assert(active() == "vanilla");
        hit(ui.row_button(kBuilt, "Play from the next start"));
        settle();
        assert(active() == kBuilt);

        // a game without a build: its permalink, to make it again
        hit(ui.row_button(kUnbuilt, "Copy its permalink"));
        assert(g_clipboard == "LINK-3333");

        // Remove...: Back (the overlay sends it as Esc) closes only the question
        hit(ui.remove_button(kBuilt));
        assert(ui.dialog());
        ui.save(dir, "phone-3-question");
        ui.key(ImGuiKey_Escape);
        assert(!ui.dialog() && listed(kBuilt) && active() == kBuilt);
        // the phone's setup says no: nothing is deleted
        { std::lock_guard lock(g_phone.mutex); g_phone.refusal = "Setup is running: wait for it, or pause it in the setup screen."; }
        hit(ui.remove_button(kBuilt));
        ui.click(ui.dialog_button("Remove##confirm"));
        settle();
        assert(listed(kBuilt) && active() == kBuilt && fs::exists(g_install / "randomizer" / "seeds" / kBuilt / "out" / "code" / "cking.rpx"));
        { std::lock_guard lock(g_phone.mutex); g_phone.refusal.clear(); }
        // the game the next start plays: the game as it is is chosen again
        hit(ui.remove_button(kBuilt));
        ui.click(ui.dialog_button("Remove##confirm"));
        ui.finish_removal(kBuilt);
        assert(active() == "vanilla" && g_phone.released == 1);
        ui.scroll_down();
        ui.save(dir, "phone-4-after");
        assert(fs::is_regular_file(g_install / ("save-randomizer-" + std::string(64, '2')) / "slot"));
        // the ones whose files are missing
        hit(ImHashStr("###missing", 0, ui.page_window()->ID));
        ui.click(ui.dialog_button("Remove##confirm"));
        for (const auto& id : {kMissing, kMissing2, kMissing3}) ui.finish_removal(id);
        assert(g_phone.released == 4 && listed(kPlayed) && listed(kUnbuilt));
    }
    fs::remove_all(g_install);
    std::puts("randomizer tab (phone): ok");
    return 0;
}
#else
int main(int argc, char** argv) {
    const char* dir = argc > 1 ? argv[1] : nullptr;
    make_install();
    randomizer_tab::register_tab();
    {
        Ui ui(1000, 760);
        ui.frames(4);
        ui.scroll_down();
        ui.save(dir, "1-list");
        ImVec2 at;
        // the game as it is has no Remove..., the game being played can't be removed
        assert(!ui.find(ui.remove_button("vanilla"), at) && ui.find(ui.row_button("vanilla", "Play from the next start"), at));
        assert(!ui.find(ui.remove_button(kPlayed), at));

        // the mouse: a click asks; Cancel, Esc and a click outside change nothing
        ui.click(ui.remove_button(kMissing));
        assert(ui.dialog() && listed(kMissing));
        ui.save(dir, "2-question-files-missing");
        ui.click(ui.dialog_button("Cancel##remove"));
        assert(!ui.dialog() && listed(kMissing));
        ui.click(ui.remove_button(kMissing));
        assert(ui.dialog());
        ui.key(ImGuiKey_Escape);
        assert(!ui.dialog() && listed(kMissing));
        ui.click(ui.remove_button(kMissing));
        ui.click(ui.dialog_button("Copy its permalink"));
        assert(ui.dialog() && g_clipboard == "LINK-4444");
        ui.click(ui.dialog_button("Remove##confirm"));
        assert(!ui.dialog());
        ui.finish_removal(kMissing);

        // the keyboard: one never built; the question starts on Cancel
        ui.mouse = false;
        ui.scroll_down();
        ui.key_to(ui.remove_button(kUnbuilt), {ImGuiKey_DownArrow, ImGuiKey_UpArrow});
        ui.key(ImGuiKey_Space);
        assert(ui.dialog() && ImGui::GetCurrentContext()->NavId == ui.dialog_button("Cancel##remove"));
        ui.key(ImGuiKey_Space);
        assert(!ui.dialog() && listed(kUnbuilt));
        ui.key_to(ui.remove_button(kUnbuilt), {ImGuiKey_DownArrow, ImGuiKey_UpArrow});
        ui.key(ImGuiKey_Space);
        ui.key_to(ui.dialog_button("Remove##confirm"), {ImGuiKey_LeftArrow});
        ui.key(ImGuiKey_Space);
        ui.finish_removal(kUnbuilt);

        // the controller: the game the next start plays; B and A on Cancel change nothing
        assert(chosen() == build_of(kBuilt));
        ui.pad_to(ui.row_button(kBuilt, "Play from the next start"), {input_map::kPadDUp, input_map::kPadDDown});
        ui.pad_to(ui.remove_button(kBuilt), {input_map::kPadDRight});
        ui.pad(input_map::kPadA);
        assert(ui.dialog() && ImGui::GetCurrentContext()->NavId == ui.dialog_button("Cancel##remove"));
        ui.back = true, ui.b_used = false;  // (overlay.cpp: B was pressed)
        ui.frames(2);
        assert(!ui.dialog() && ui.b_used && listed(kBuilt));  // ... and B does not also close the menu
        ui.pad_to(ui.remove_button(kBuilt), {input_map::kPadDRight});
        ui.pad(input_map::kPadA);
        ui.pad(input_map::kPadA);
        assert(!ui.dialog() && listed(kBuilt) && chosen() == build_of(kBuilt));
        ui.pad_to(ui.remove_button(kBuilt), {input_map::kPadDRight});
        ui.pad(input_map::kPadA);
        ui.save(dir, "3-question-next-start");
        ui.pad_to(ui.dialog_button("Remove##confirm"), {input_map::kPadDLeft});
        ui.pad(input_map::kPadA);
        ui.finish_removal(kBuilt);
        assert(chosen() == kNormal);
        assert(mods::code::poll_build_json(g_install / "randomizer" / "seeds.json")->get("playing").string() == "vanilla");
        assert(fs::is_regular_file(g_install / ("save-randomizer-" + std::string(64, '2')) / "slot"));
        ui.scroll_down();
        ui.save(dir, "4-list-after");

        // all the ones whose files are missing
        ui.click(ImHashStr("###missing", 0, ui.page_window()->ID));
        assert(ui.dialog() && listed(kMissing2) && listed(kMissing3));
        ui.save(dir, "5-question-all-missing");
        ui.click(ui.dialog_button("Remove##confirm"));
        ui.finish_removal(kMissing2);
        ui.finish_removal(kMissing3);
        assert(listed(kPlayed) && fs::exists(g_install / "randomizer" / "seeds" / kPlayed / "out" / "code" / "cking.rpx"));
        ui.scroll_down();
        ui.save(dir, "6-list-after-all");
    }
    fs::remove_all(g_install);
    std::puts("randomizer tab: ok");
    return 0;
}
#endif
