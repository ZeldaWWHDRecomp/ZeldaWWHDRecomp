// The look of the Settings 2.0 pages (the approved in-game mockups): a wide dark panel, pill tabs between L and R,
// a search bar, preset cards, one row per option (name and a line of help on the left, its control on the right),
// folding section bars and controller hints at the foot. Included by overlay.cpp inside its namespace; the old
// tabs (New Settings layout off) do not use any of it.

// sizes in the mockups are for the 17 px menu font
float s2px(float v) { return v * ImGui::GetStyle().FontSizeBase / 17.0f; }
constexpr ImU32 kS2Text = IM_COL32(232, 244, 248, 255), kS2Muted = IM_COL32(157, 184, 199, 255),
                kS2Accent = IM_COL32(140, 242, 217, 255), kS2Gold = IM_COL32(255, 217, 89, 255),
                kS2Line = IM_COL32(77, 158, 179, 64);

// colours and spacing of the whole window; pushed before Begin, popped after End
struct S2Style {
    int colors = 0, vars = 0;
    void color(ImGuiCol c, ImU32 v) { ImGui::PushStyleColor(c, v); colors++; }
    void push() {
        color(ImGuiCol_WindowBg, IM_COL32(8, 18, 31, 249));
        color(ImGuiCol_Border, IM_COL32(77, 158, 179, 115));
        color(ImGuiCol_Text, kS2Text);
        color(ImGuiCol_TextDisabled, kS2Muted);
        color(ImGuiCol_FrameBg, IM_COL32(26, 56, 82, 217));
        color(ImGuiCol_FrameBgHovered, IM_COL32(41, 112, 143, 190));
        color(ImGuiCol_FrameBgActive, IM_COL32(41, 112, 143, 255));
        color(ImGuiCol_Button, IM_COL32(31, 92, 122, 255));
        color(ImGuiCol_ButtonHovered, IM_COL32(51, 133, 159, 255));
        color(ImGuiCol_CheckMark, kS2Accent);
        color(ImGuiCol_Header, IM_COL32(20, 61, 87, 255));
        color(ImGuiCol_HeaderHovered, IM_COL32(41, 112, 143, 255));
        color(ImGuiCol_PopupBg, IM_COL32(12, 28, 46, 252));
        color(ImGuiCol_Separator, kS2Line);
        color(ImGuiCol_NavCursor, kS2Gold);
        auto var = [this](ImGuiStyleVar v, float x) { ImGui::PushStyleVar(v, x); vars++; };
        auto var2 = [this](ImGuiStyleVar v, ImVec2 x) { ImGui::PushStyleVar(v, x); vars++; };
        var(ImGuiStyleVar_WindowRounding, s2px(10));
        var(ImGuiStyleVar_WindowBorderSize, 1);
        var2(ImGuiStyleVar_WindowPadding, ImVec2(s2px(28), s2px(20)));
        var(ImGuiStyleVar_FrameRounding, s2px(5));
        var2(ImGuiStyleVar_FramePadding, ImVec2(s2px(12), s2px(8)));
        var2(ImGuiStyleVar_ItemSpacing, ImVec2(s2px(10), s2px(8)));
    }
    ~S2Style() {
        ImGui::PopStyleVar(vars);
        ImGui::PopStyleColor(colors);
    }
};

// a controller button's badge ("L", "B", ...); returns its width. Drawn only, no item.
float s2_glyph_width(const char* t) { return std::max(s2px(28), ImGui::CalcTextSize(t).x * 0.75f + s2px(12)); }
void s2_glyph_at(ImVec2 p, const char* t) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float w = s2_glyph_width(t), h = s2px(24), fs = s2px(13);
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(31, 92, 122, 255), h / 2);
    const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(fs, FLT_MAX, 0, t);
    dl->AddText(ImGui::GetFont(), fs, ImVec2(p.x + (w - ts.x) / 2, p.y + (h - ts.y) / 2), kS2Text, t);
}
void s2_glyph(const char* t, float line_height) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    s2_glyph_at(ImVec2(p.x, p.y + (line_height - s2px(24)) / 2), t);
    ImGui::Dummy(ImVec2(s2_glyph_width(t), line_height));
}
void s2_text(float size, ImU32 color, const char* text, float wrap = 0) {
    ImGui::PushFont(nullptr, s2px(size));
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    if (wrap > 0) ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap);
    ImGui::TextUnformatted(text);
    if (wrap > 0) ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

// "Settings" and the way back, then the pages between L and R. Sets U.tab.
void s2_header(const std::vector<ext::ShownTab>& tabs, bool& open) {
    const float top = ImGui::GetCursorPosY(), right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
    s2_text(22, kS2Text, "Settings");
    const char* back = g_search[0] ? "Clear search" : "Back to the game";
    const float bw = s2_glyph_width("B") + s2px(8) + ImGui::CalcTextSize(back).x;
    ImGui::SetCursorPos(ImVec2(right - bw, top));
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);  // a controller closes with B itself
    const bool clicked = ImGui::InvisibleButton("##s2back", ImVec2(bw, s2px(26)));
    ImGui::PopItemFlag();
    s2_glyph_at(ImVec2(p.x, p.y + 1), "B");
    ImGui::GetWindowDrawList()->AddText(ImVec2(p.x + s2_glyph_width("B") + s2px(8), p.y + (s2px(26) - ImGui::GetFontSize()) / 2),
                                        kS2Muted, back);
    if (clicked) {
        if (g_search[0]) g_search[0] = 0;
        else open = false;
    }
    ImGui::Spacing();

    const float h = s2px(34), gap = s2px(6), pad = s2px(16);
    int visible = 0;
    float total = 0;
    for (const ext::ShownTab& t : tabs)
        if (t.visible()) visible++, total += ImGui::CalcTextSize(t.name.c_str()).x;
    // narrower pills before a second row
    const float room = ImGui::GetContentRegionAvail().x - (s2_glyph_width("L") + gap) * 2 - gap * visible - total;
    const float inner = std::max(s2px(7), std::min(pad, room / (2 * std::max(1, visible))));
    s2_glyph("L", h);
    if (U.select_tab >= 0 && U.select_tab < int(tabs.size())) {
        if (U.tab != U.select_tab) U.cap_action = -1, g_capturing_keys = false, U.cap_note.clear();
        U.tab = U.select_tab;
    }
    U.select_tab = -1;
    if (U.tab < 0 || U.tab >= int(tabs.size()) || !tabs[U.tab].visible()) U.tab = 0;
    for (int i = 0; i < int(tabs.size()); i++) {
        if (!tabs[i].visible()) continue;
        const float w = ImGui::CalcTextSize(tabs[i].name.c_str()).x + inner * 2;
        ImGui::SameLine(0, gap);
        if (ImGui::GetContentRegionAvail().x < w) ImGui::NewLine();
        const bool on = U.tab == i;
        ImGui::PushID(i);
        ImGui::PushStyleColor(ImGuiCol_Button, on ? IM_COL32(41, 112, 143, 255) : IM_COL32(20, 61, 87, 255));
        const bool pressed = ImGui::Button(tabs[i].name.c_str(), ImVec2(w, h));
        ImGui::PopStyleColor();
        if (on) {
            const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(a.x + 2, b.y - s2px(3)), ImVec2(b.x - 2, b.y), kS2Accent);
        }
        if (pressed && U.tab != i) U.cap_action = -1, g_capturing_keys = false, U.cap_note.clear(), U.tab = i, g_search[0] = 0;
        ImGui::PopID();
    }
    ImGui::SameLine(0, gap);
    s2_glyph("R", h);
    ImGui::Spacing();
}

void s2_search_bar() {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    // Y: to the search field
    if (navigation_pressed(input_map::menu_input(input_map::kY)) && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId))
        ImGui::SetKeyboardFocusHere();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(s2px(40), s2px(10)));
    ImGui::SetNextItemWidth(w);
    text_entry::field("##settings2_search", g_search, sizeof g_search, 0, "Search all settings: try fps, ZL or touch");
    ImGui::PopStyleVar();
    const float h = ImGui::GetItemRectSize().y, r = s2px(5);
    const ImVec2 c(p.x + s2px(19), p.y + h / 2 - s2px(1));
    dl->AddCircle(c, r, kS2Muted, 0, s2px(1.8f));
    dl->AddLine(ImVec2(c.x + r * 0.7f, c.y + r * 0.7f), ImVec2(c.x + r * 1.9f, c.y + r * 1.9f), kS2Muted, s2px(1.8f));
    s2_glyph_at(ImVec2(p.x + w - s2px(38), p.y + (h - s2px(24)) / 2), "Y");
}

// ---- controls of a row
struct S2Choice {
    std::string value, label;
    bool enabled = true;
};
// the choices of an option whose row is a set of radios or a combo (values as kRowValues takes them); empty: the
// option keeps its own drawing
std::vector<S2Choice> s2_choices(std::string_view id) {
    std::vector<S2Choice> c;
    auto feature = [](auto f) { return render::feature_available(f); };
    if (id == "performance.frame_rate") {
#if WWHD_DECOMP
        return c;  // true logic has choices of its own
#endif
        c = {{"30", "30 fps (original)"}, {"40", "40 fps"}, {"60", "60 fps"}, {"90", "90 fps"}, {"120", "120 fps"}, {"240", "240 fps"}};
        if (framegen::available()) c.push_back({"gen", "60 fps (generated, experimental)", !framegen::env_override()});
    } else if (id == "performance.internal_resolution") {
        c = {{"1", "1x (1280x720)"}, {"1.5", "1.5x (1920x1080)"}, {"2", "2x (2560x1440)"}, {"3", "3x (3840x2160)"}};
#ifndef __ANDROID__
        c.push_back({"5", "5x (6400x3600)"});
        c.push_back({"6", "6x (7680x4320)"});
#endif
    } else if (id == "performance.dynamic_resolution") {
        c = {{"0", "Off"}, {"0.75", "Down to 75%"}, {"0.5", "Down to 50%"}};
    } else if (id == "performance.grass_distance") {
        c = {{"0", "All (original)"}, {"4000", "Far"}, {"3000", "Medium"}, {"2000", "Near"}};
    } else if (id == "performance.shader_compile") {
        c = {{"0", "Off (exact)"}, {"fast", "Fast"}};
    } else if (id == "picture.scale_filter") {
        c = {{"0", "Smooth"}, {"1", "Sharp"}, {"2", "Integer scale (pixel exact)"}};
    } else if (id == "picture.cloud_style") {
        c = {{"0", "Original"}, {"1", "Toon (Lite)"}, {"2", "Toon (High)"}};
    } else if (id == "picture.ao") {
        const bool ok = feature(render::kFeatureAO);
        c = {{"0", "Original", ok}, {"1", "Centre fix", ok}, {"2", "Centre + noise fix", ok}};
    } else if (id == "picture.shadow_blur") {
        const bool ok = feature(render::kFeatureShadowBlur);
        c = {{"0", "Original"}, {"1", "Depth-aware", ok}, {"2", "Hybrid", ok}};
    } else if (id == "picture.gamepad_view") {
        if (hostui::drc_modes() >= 4) {
            const char* const modes[] = {"Separate window", "Picture-in-picture", "Automatic picture-in-picture", "Off", "GamePad only"};
            for (int i = 0; i < 5; i++)
                if (hostui::drc_mode_offered(i)) c.push_back({std::to_string(i), modes[i]});
        }
    } else if (id == "picture.song_list") {
        c = {{"1", "Show"}, {"0", "Hide"}};
    } else if (id == "system.language") {
        for (int i : {1, 2, 5, 3, 4, 8, 9, 10, 7, 0, 6, 11})
            if (game_lang::is_available(i)) c.push_back({std::to_string(i), game_lang::name(i)});
        for (int region : {(int)game_lang::kEurope, (int)game_lang::kJapan})
            for (int i : game_lang::source_languages(region))
                c.push_back({std::to_string(region) + ":" + std::to_string(i),
                             std::string(game_lang::name(i)) + (region == game_lang::kEurope ? " (European game)" : " (Japanese game)")});
    } else if (id == "picture.aa") {
        for (int i = 0; i < render::kAaModes; i++) {
            const int m = render::aa::kShown[i];
            if ((m != render::kAaFxaa || feature(render::kFeatureFXAA)) && (m != render::kAaSmaa || feature(render::kFeatureSMAA)) &&
                (m != render::kAaTemporal || feature(render::kFeatureTAA)))
                c.push_back({std::to_string(m), render::aa::kShownNames[i]});
        }
    }
    return c;
}
struct S2Range { const char* id; float lo, hi, scale; const char* fmt; };
constexpr S2Range kS2Ranges[] = {
    {"picture.bloom", 0, 200, 100, "%.0f%%"},       {"picture.horizon_haze", 0, 100, 100, "%.0f%%"},
    {"picture.sharpen", 0, 100, 100, "%.0f%%"},     {"sound.master", 0, 100, 1, "%.0f%%"},
    {"sound.music", 0, 100, 1, "%.0f%%"},           {"sound.effects", 0, 100, 1, "%.0f%%"},
    {"sound.voices", 0, 100, 1, "%.0f%%"},          {"sound.ambience", 0, 100, 1, "%.0f%%"},
    {"sound.gamepad_volume", 0, 100, 1, "%.0f%%"},
};

// the first sentence of the option's help text, or a line of its own where that sentence does not stand alone
std::string s2_help_line(const s2::Option& o) {
    if (!strcmp(o.id, "performance.frame_rate")) return "Extra frames are drawn between the game's own; the game itself runs at 30.";
    if (!strcmp(o.id, "system.language")) return "The game shows the languages its disc carries.";
    const char* h = o.help;
    if (const std::string b = builtin_id(o); !b.empty())
        if (const auto* e = mods::manager::find(b)) h = e->description;
    if (!h) return {};
    std::string s = h;
    for (char& ch : s)
        if (ch == '\n') ch = ' ';
    for (size_t i = 0; i + 1 < s.size(); i++)
        if (s[i] == '.' && s[i + 1] == ' ') return s.substr(0, i + 1);
    return s;
}
const char* s2_label(const s2::Option& o) {
    if (const std::string b = builtin_id(o); !b.empty())
        if (const auto* e = mods::manager::find(b)) return e->name;
    // (these labels carry their current value: the row shows that in the control)
    if (!strcmp(o.id, "performance.shader_compile")) return "Shader compile";
    if (!strcmp(o.id, "picture.ao")) return "Ambient occlusion";
    if (!strcmp(o.id, "picture.cloud_style")) return "Clouds";
    return o.label;
}
constexpr float kS2ControlWidth = 280;

// a volume while its slider is held: heard at once, saved once on release (as the old rows do)
bool s2_volume(std::string_view id, float gain, bool save) {
    static const std::pair<const char*, audio::Sound> kKinds[] = {{"sound.music", audio::Sound::kMusic},
        {"sound.effects", audio::Sound::kEffects}, {"sound.voices", audio::Sound::kVoices}, {"sound.ambience", audio::Sound::kAmbience}};
    if (id == "sound.master") {
        hostui::post([gain, save] { audio::set_master_volume(gain, save); });
        return true;
    }
    for (const auto& [name, kind] : kKinds)
        if (id == name) {
            hostui::post([kind = kind, gain, save] { audio::set_sound_volume(kind, gain, save); });
            return true;
        }
    return false;
}

enum class S2Control { Own, Toggle, Choice, Slider, Feature };
S2Control s2_control(const s2::Option& o) {
    // a built-in feature: its switch on the right, its own options below while it is on
    if (const std::string b = builtin_id(o); !b.empty() && mods::manager::find(b)) return S2Control::Feature;
    std::string v;
    if (!row_value(o, v)) return S2Control::Own;
    if (!s2_choices(o.id).empty()) return S2Control::Choice;
    for (const S2Range& r : kS2Ranges)
        if (!strcmp(r.id, o.id)) return S2Control::Slider;
    return o.kind == s2::Kind::Toggle ? S2Control::Toggle : S2Control::Own;
}

void s2_control_widget(const s2::Option& o, S2Control kind) {
    std::string v;
    row_value(o, v);
    const float w = s2px(kS2ControlWidth);
    ImGui::BeginDisabled(!preset_value_applies(o));
    if (kind == S2Control::Toggle || kind == S2Control::Feature) {
        bool on = text_on(v);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + w - ImGui::GetFrameHeight());
        if (ImGui::Checkbox("##v", &on)) set_row_value(o, on ? "1" : "0");
    } else if (kind == S2Control::Choice) {
        const std::vector<S2Choice> choices = s2_choices(o.id);
        std::string shown = v;
        for (const S2Choice& c : choices)
            if (same_value(v, c.value)) shown = c.label;
        ImGui::SetNextItemWidth(w);
        if (ImGui::BeginCombo("##v", shown.c_str())) {
            for (const S2Choice& c : choices) {
                const bool on = same_value(v, c.value);
                if (ImGui::Selectable(c.label.c_str(), on, c.enabled ? 0 : ImGuiSelectableFlags_Disabled) && !on) set_row_value(o, c.value);
                if (on) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
    } else {
        for (const S2Range& r : kS2Ranges)
            if (!strcmp(r.id, o.id)) {
                float x = text_float(v) * r.scale;
                const std::string_view id = o.id;
                const bool mute = id == "sound.master";
                ImGui::SetNextItemWidth(mute ? w - ImGui::CalcTextSize("Mute").x - ImGui::GetStyle().FramePadding.x * 2 -
                                                   ImGui::GetStyle().ItemSpacing.x : w);
                const bool moved = ImGui::SliderFloat("##v", &x, r.lo, r.hi, r.fmt, ImGuiSliderFlags_AlwaysClamp);
                if (moved && !s2_volume(id, x / 100.0f, false)) set_row_value(o, num_text(x / r.scale));
                if (ImGui::IsItemDeactivatedAfterEdit()) s2_volume(id, x / 100.0f, true);
                if (mute) {
                    ImGui::SameLine();
                    if (ImGui::Button("Mute")) s2_volume(id, 0, true);
                }
            }
    }
    ImGui::EndDisabled();
}

// the HUD parts: several controls under one option, each drawn as a row of its own
void s2_hud_parts() {
    const float control = s2px(kS2ControlWidth);
    bool first = true;
    auto begin = [&](const char* name, const char* about) {
        if (!first) ImGui::Separator();
        first = false;
        const float left = ImGui::GetCursorPosX(), avail = ImGui::GetContentRegionAvail().x, top = ImGui::GetCursorPosY();
        const float text_w = std::max(s2px(140), avail - control - s2px(24));
        ImGui::BeginGroup();
        s2_text(15, kS2Text, name, text_w);
        if (about) s2_text(13, kS2Muted, about, text_w);
        ImGui::EndGroup();
        return std::array<float, 4>{left, avail, top, ImGui::GetCursorPosY()};
    };
    // the control at the right, centred on the text beside it
    auto place = [](const std::array<float, 4>& at, float width) {
        const float height = at[3] - ImGui::GetStyle().ItemSpacing.y - at[2];
        ImGui::SetCursorPos(ImVec2(at[0] + at[1] - width, at[2] + std::max(0.0f, (height - ImGui::GetFrameHeight()) / 2)));
    };
    // below both columns; the space is an item (ImGui asserts on a cursor moved past the last one)
    auto end = [](const std::array<float, 4>& at) {
        const float y = ImGui::GetCursorPosY();
        if (at[3] > y) ImGui::Dummy(ImVec2(0, std::max(0.0f, at[3] - y - ImGui::GetStyle().ItemSpacing.y)));
    };
    mods::hudparts::draw_settings(
        [&](const char* name, const char* about, auto&& widget) {
            const auto at = begin(name, about);
            ImGui::PushID(name);
            place(at, control);
            ImGui::SetNextItemWidth(control);
            if (!strcmp(name, "Always hide")) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + control - ImGui::GetFrameHeight());
            widget("##v");
            ImGui::PopID();
            end(at);
        },
        [&](const char* a, const char* b) {
            const auto at = begin("Reset", nullptr);
            const float pad = ImGui::GetStyle().FramePadding.x * 2;
            place(at, ImGui::CalcTextSize(a).x + ImGui::CalcTextSize(b).x + pad * 2 + ImGui::GetStyle().ItemSpacing.x);
            int pressed = ImGui::Button(a) ? 1 : 0;
            ImGui::SameLine();
            if (ImGui::Button(b)) pressed = 2;
            end(at);
            return pressed;
        });
}

// One option: name (with the changed dot) and help on the left, its control on the right, a line below. `crumb`:
// where the option lives (search results).
// false: the option drew nothing here (no line, no crumb)
bool s2_row(const s2::Option& o, const char* crumb = nullptr) {
    if (!row_drawer(o)) return false;
    const S2Control kind = s2_control(o);
    ImGui::PushID(o.id);
    const float left = ImGui::GetCursorPosX(), avail = ImGui::GetContentRegionAvail().x;
    const float control = s2px(kS2ControlWidth), indent = s2px(18);
    const float text_w = std::max(s2px(140), avail - (kind == S2Control::Own ? 0 : control + s2px(24)) - indent);
    // the options that drew nothing the last time get no crumb (one that starts to draw again gets it next frame)
    static std::set<std::string_view> empty;
    const float start = ImGui::GetCursorPosY();
    if (crumb && !(kind == S2Control::Own && empty.count(o.id))) s2_text(13, kS2Muted, crumb);
    const float top = ImGui::GetCursorPosY();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    if (changed_from_default(o))
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(at.x + s2px(5), at.y + s2px(9)), s2px(4), kS2Accent);
    ImGui::SetCursorPosX(left + indent);
    ImGui::BeginGroup();
    // an option that draws itself (bindings, save slots, ...) has its own names; only those without get one here
    if (kind != S2Control::Own || (o.flags & s2::kShowLabel)) {
        s2_text(15, kS2Text, s2_label(o), text_w);
        if (const std::string help_line = s2_help_line(o); !help_line.empty() && kind != S2Control::Own)
            s2_text(13, kS2Muted, help_line.c_str(), text_w);
    }
    if (kind == S2Control::Own) {
        if (!strcmp(o.id, "game.hud_parts")) s2_hud_parts();
        else row_drawer(o)();
    }
    ImGui::EndGroup();
    float bottom = ImGui::GetCursorPosY();
    if (kind == S2Control::Own && ImGui::GetItemRectSize().y <= 0) {
        ImGui::SetCursorPos(ImVec2(left, start));
        ImGui::PopID();
        empty.insert(o.id);
        return false;
    }
    empty.erase(o.id);
    if (kind != S2Control::Own) {
        const float height = bottom - ImGui::GetStyle().ItemSpacing.y - top;
        ImGui::SetCursorPos(ImVec2(left + avail - control, top + std::max(0.0f, (height - ImGui::GetFrameHeight()) / 2)));
        s2_control_widget(o, kind);
        bottom = std::max(bottom, ImGui::GetCursorPosY());
        ImGui::SetCursorPos(ImVec2(left, bottom));
    }
    if (kind == S2Control::Feature) {
        const std::string b = builtin_id(o);
        const auto* e = mods::manager::find(b);
        ImGui::Indent(indent);
        if (e->restart_required) s2_text(13, kS2Muted, "Changes apply after a restart.");
        if (const char* env = e->startup_env ? getenv(e->startup_env) : nullptr)
            note("%s=%s overrides the saved choice at startup.", e->startup_env, env);
        if (e->enabled()) builtin_options(b);
        ImGui::Unindent(indent);
    }
    ImGui::Separator();
    ImGui::PopID();
    return true;
}

// ---- Quick setup
void s2_presets() {
    const s2::Preset* now = nullptr;
    for (const s2::Preset& p : s2::kPresets)
        if (!now && preset_matches(p)) now = &p;
    std::string custom;
    const bool have_custom = hostui::get(kCustomPresetKey, custom) && !custom.empty();
    const float avail = ImGui::GetContentRegionAvail().x, gap = s2px(12);
    const int per_row = avail >= s2px(850) ? 5 : avail >= s2px(520) ? 3 : 2;
    const float w = (avail - gap * (per_row - 1)) / per_row, pad = s2px(14), name = s2px(16), small = s2px(13);
    ImFont* font = ImGui::GetFont();
    // every card as high as the longest text needs
    float h = s2px(92);
    for (const s2::Preset& p : s2::kPresets)
        h = std::max(h, font->CalcTextSizeA(small, FLT_MAX, w - pad * 2, p.summary).y + name + pad * 2 + s2px(8));
    int i = 0;
    auto card = [&](const char* title, const char* text, bool on) {
        if (i++ % per_row) ImGui::SameLine(0, gap);
        const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + w, a.y + h);
        ImGui::PushID(title);
        const bool pressed = ImGui::InvisibleButton("##card", ImVec2(w, h), ImGuiButtonFlags_EnableNav);
        ImGui::PopID();
        const bool hot = ImGui::IsItemHovered() || ImGui::IsItemFocused();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(a, b, on ? IM_COL32(41, 112, 143, 140) : hot ? IM_COL32(41, 112, 143, 90) : IM_COL32(26, 56, 82, 140), s2px(8));
        dl->AddRect(a, b, on ? kS2Gold : IM_COL32(77, 158, 179, 115), s2px(8), on ? s2px(2) : 1);
        dl->AddText(font, name, ImVec2(a.x + pad, a.y + pad), kS2Text, title);
        if (on) {
            const ImVec2 ts = font->CalcTextSizeA(small, FLT_MAX, 0, "Selected");
            // (under the name when the card is too narrow for both)
            if (font->CalcTextSizeA(name, FLT_MAX, 0, title).x + ts.x + pad * 3 <= w)
                dl->AddText(font, small, ImVec2(b.x - pad - ts.x, a.y + pad + 2), kS2Accent, "Selected");
        }
        dl->AddText(font, small, ImVec2(a.x + pad, a.y + pad + name + s2px(8)), IM_COL32(201, 221, 230, 255), text, nullptr, w - pad * 2);
        return pressed;
    };
    for (const s2::Preset& p : s2::kPresets)
        if (card(p.name, p.summary, now == &p)) {
            if (!now) save_custom();
            apply_preset(p);
        }
    ImGui::BeginDisabled(now && !have_custom);
    if (card("Custom", now ? (have_custom ? "Your own settings, as you left them" : "Change any option to make your own")
                           : "Your own settings", !now) && now)
        apply_custom(custom);
    ImGui::EndDisabled();
}

void s2_quick_setup() {
    s2_text(17, kS2Text, "Start from a preset");
    s2_text(13, kS2Muted, "Change anything afterwards and it shows Custom.");
    s2_presets();
    ImGui::Spacing();
    s2_text(17, kS2Text, "Most changed");
    for (const char* id : s2::kQuickSetup)
        if (const s2::Option* o = s2::find(id); o && row_applies(*o)) s2_row(*o);
}

// ---- search
void s2_search_results(const std::string& query) {
    std::string q = query;
    for (char& c : q) c = char(std::tolower((unsigned char)c));
    std::set<std::string> shown;
    std::vector<const s2::Option*> rows;
    for (const s2::Option& o : s2::kOptions) {
        if (!matches(o, q) || !row_applies(o)) continue;
        const s2::Option* row = row_of(o);
        if (!row_applies(*row)) continue;
        // System > Debug only with that page's Show advanced, here too
        if ((row->flags & s2::kDebug) && !advanced_shown(int(s2::Page::System))) continue;
        if (shown.insert(row->id).second) rows.push_back(row);
    }
    if (rows.empty()) {
        note("Nothing found for \"%s\".", query.c_str());
        return;
    }
    // some options draw nothing here: the count is of those shown (as of the frame before)
    static std::string counted;
    static size_t drawn = 0;
    if (counted != query) counted = query, drawn = rows.size();
    char count[32];
    snprintf(count, sizeof count, "%zu result%s", drawn, drawn == 1 ? "" : "s");
    s2_text(13, kS2Muted, count);
    size_t now = 0;
    for (const s2::Option* row : rows) {
        std::string crumb = std::string(s2::page_name(row->page)) + "  \xE2\x80\xBA  " + row->section;
        for (char& c : crumb)
            if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
        if (row->flags & s2::kOwnPage) {
            // drawn by its page (Mods): a way there
            s2_text(13, kS2Muted, crumb.c_str());
            std::string label = std::string(row->label) + "  (open " + s2::page_name(row->page) + ")";
            if (ImGui::Button(label.c_str())) {
                U.select_tab = ext::tab_index(ext::kPageTabs[int(row->page)].id);
                g_search[0] = 0;
            }
            ImGui::Separator();
            now++;
        } else {
            now += s2_row(*row, crumb.c_str());
        }
    }
    drawn = now;
}

// ---- a goal page: folding section bars
void s2_sections(int page) {
    bool first = true;
    for (const s2::Section& s : s2::kSections) {
        if (int(s.page) != page) continue;
        const s2::Option* lead = nullptr;
        for (const s2::Option& o : s2::kOptions)
            if (!lead && int(o.page) == page && !strcmp(o.section, s.name) && row_visible(o, page)) lead = &o;
        if (!lead) continue;
        ImGui::PushID(s.name);
        bool resets = false, changed = false;
        section_reset(page, s.name, resets, changed);
        const float reset_w = ImGui::CalcTextSize("Reset section").x + ImGui::GetStyle().FramePadding.x * 2;
        const float h = s2px(36), bar_w = ImGui::GetContentRegionAvail().x - (resets ? reset_w + ImGui::GetStyle().ItemSpacing.x : 0);
        // open state kept by ImGui for the session; the first section starts open
        ImGuiStorage* store = ImGui::GetStateStorage();
        const ImGuiID key = ImGui::GetID("open");
        bool is_open_now = store->GetBool(key, first);
        const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + bar_w, a.y + h);
        if (ImGui::InvisibleButton("##bar", ImVec2(bar_w, h), ImGuiButtonFlags_EnableNav)) store->SetBool(key, is_open_now = !is_open_now);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(a, b, ImGui::IsItemHovered() || ImGui::IsItemFocused() ? IM_COL32(41, 112, 143, 255) : IM_COL32(20, 61, 87, 255), s2px(5));
        const ImVec2 c(a.x + s2px(18), a.y + h / 2);
        const float t = s2px(5);
        if (is_open_now) dl->AddTriangleFilled(ImVec2(c.x - t, c.y - t * 0.6f), ImVec2(c.x + t, c.y - t * 0.6f), ImVec2(c.x, c.y + t * 0.8f), kS2Text);
        else dl->AddTriangleFilled(ImVec2(c.x - t * 0.6f, c.y - t), ImVec2(c.x - t * 0.6f, c.y + t), ImVec2(c.x + t * 0.8f, c.y), kS2Text);
        dl->AddText(ImVec2(a.x + s2px(36), a.y + (h - ImGui::GetFontSize()) / 2), kS2Text, s.name);
        // folded: what the section's first option is set to
        std::string v;
        if (!is_open_now && s2_control(*lead) == S2Control::Choice && row_value(*lead, v))
            for (const S2Choice& choice : s2_choices(lead->id))
                if (same_value(v, choice.value)) {
                    const std::string summary = std::string(s2_label(*lead)) + ": " + choice.label;
                    const float tw = ImGui::CalcTextSize(summary.c_str()).x;
                    dl->AddText(ImVec2(b.x - tw - s2px(14), a.y + (h - ImGui::GetFontSize()) / 2), IM_COL32(201, 221, 230, 255), summary.c_str());
                }
        if (resets) {
            ImGui::SameLine();
            ImGui::BeginDisabled(!changed);
            if (ImGui::Button("Reset section", ImVec2(reset_w, h))) reset_section(page, s.name);
            ImGui::EndDisabled();
        }
        if (is_open_now)
            for (const s2::Option& o : s2::kOptions)
                if (int(o.page) == page && !strcmp(o.section, s.name) && row_visible(o, page)) s2_row(o);
        ImGui::PopID();
        first = false;
    }
    if (first) note("This page's options are advanced ones: Show advanced below shows them.");
}

// the controller hints at the foot, and Quit Game at the right
void quit_row(bool& open);
void s2_footer(bool& open) {
    const float h = ImGui::GetFrameHeight();
    const float top = ImGui::GetCursorPosY();
    bool first = true;
    auto hint = [&](const char* a, const char* b, const char* text) {
        if (!first) ImGui::SameLine(0, s2px(18));
        first = false;
        s2_glyph(a, h);
        if (b) ImGui::SameLine(0, s2px(6)), s2_glyph(b, h);
        ImGui::SameLine(0, s2px(6));
        ImGui::AlignTextToFramePadding();
        s2_text(13, kS2Muted, text);
    };
    if (ImGui::GetContentRegionAvail().x > s2px(620)) {
        hint("L", "R", "Pages");
        hint("A", nullptr, "Choose");
        hint("Y", nullptr, "Search");
        ImGui::SameLine(0, s2px(18));
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + s2px(4), p.y + h / 2), s2px(4), kS2Accent);
        ImGui::Dummy(ImVec2(s2px(14), h));
        ImGui::SameLine(0, 0);
        ImGui::AlignTextToFramePadding();
        s2_text(13, kS2Muted, "Changed from default");
        ImGui::SameLine();
    }
    ImGui::SetCursorPosY(top);
    quit_row(open);
}

void settings2_page(int page) {
    if (g_search[0]) {
        s2_search_results(g_search);
        controls_dialogs();  // (a binding found here may ask its question)
        return;
    }
    switch (page) {
    case int(s2::Page::QuickSetup): s2_quick_setup(); return;
    case int(s2::Page::Mods): tab_mods(); return;  // (without the built-in features: mods_host().hide_builtin)
    case int(s2::Page::Help): heading("About"); help_about(); return;
    default: break;
    }
    s2_sections(page);
    if (page == int(s2::Page::Controls)) controls_dialogs();
    ImGui::Spacing();
    bool adv = advanced_shown(page), v;
    if (check("Show advanced", adv, &v)) set_advanced_shown(page, v);
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    s2_text(13, kS2Muted, page == int(s2::Page::System) ? "Less common options of this page, and Debug"
                                                        : "Less common options of this page");
}
