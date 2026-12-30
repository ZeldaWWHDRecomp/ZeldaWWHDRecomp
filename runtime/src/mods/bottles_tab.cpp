// SPDX-License-Identifier: MPL-2.0
// Settings > Bottles: joining a Tingle Bottle server (the warning first), and the received bottles (report, hide).
#include <cstdio>
#include <cstring>
#include <string>

#include "imgui.h"

#include "mods/bottles.h"
#include "overlay/extensions.h"

namespace mods::bottles::ui {
namespace {
char g_address[208], g_secret[208], g_name[64];
bool g_filled, g_asking;  // asking: the warning for g_address shows
bool g_scroll;            // bring the question's buttons into view once
const char kPrivacy[] =
    "Sent to the server: your bottle's name, message, pictograph and the place's name, your Yeahs and reports, and a "
    "key made for that server. Its operator sees them and your IP address. Strangers may see what you send, and you "
    "may see content the operator has not reviewed. The connection is encrypted; the operator can read everything.";

// pasted addresses and secrets often bring spaces or a line break along
void trim(char* text) {
    std::string s = text;
    const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    s = a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    std::memcpy(text, s.c_str(), s.size() + 1);
}

void draw() {
    const Status s = status();
    if (!g_filled) {
        g_filled = true;
        std::snprintf(g_address, sizeof g_address, "%s", s.server.c_str());
        std::snprintf(g_secret, sizeof g_secret, "%s", s.secret.c_str());
        std::snprintf(g_name, sizeof g_name, "%s", s.name.c_str());
    }
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted("Tingle Bottles can travel through a server that someone runs. Off until you join one.");
    if (!g_asking) ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "%s", kWarning);  // (the question shows it)
    if (!available()) {
        ImGui::TextUnformatted("Not available in this randomized game: the randomizer changed code that Tingle Bottles needs, or it is not checked for this region.");
        ImGui::PopTextWrapPos();
        return;
    }
    if (s.on && !active_at_launch())
        ImGui::TextUnformatted("Restart the game, or the names and messages of received bottles stay blank.");
    ImGui::Separator();
    bool on = s.on;
    if (!s.server.empty() && joined_before(s.server)) {
        if (ImGui::Checkbox("Tingle Bottles on", &on)) set_on(on);
        ImGui::SameLine();
        ImGui::TextUnformatted(s.server.c_str());
    }
    ImGui::InputText("Your name (10 letters)", g_name, sizeof g_name);
    if (ImGui::IsItemDeactivatedAfterEdit()) set_name(g_name);
    if (ImGui::InputText("Server address", g_address, sizeof g_address)) {
        g_secret[0] = 0;  // a secret belongs to one server: never send it to another one
        g_asking = false, cancel_query();
    }
    ImGui::InputText("Join secret (private servers)", g_secret, sizeof g_secret, ImGuiInputTextFlags_Password);
    if (ImGui::Button("Join this server...")) {
        trim(g_address);
        if (g_address[0]) g_asking = true, g_scroll = true, cancel_query();
    }
    if (joined_before(g_address)) {
        ImGui::SameLine();
        if (ImGui::Button("Forget this server")) forget(g_address), g_asking = false, g_secret[0] = 0;
    }
    if (g_asking) {  // nothing is sent to the address before this is accepted
        ImGui::Spacing();
        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "%s", kWarning);
        ImGui::TextUnformatted(kPrivacy);
        const Query q = query();
        if (q.joined && q.address == g_address) g_asking = false;
        const bool answered = q.done && q.address == g_address;
        if (!answered) {
            if (q.busy && q.address == g_address) ImGui::TextUnformatted("Asking the server...");
            else if (ImGui::Button("I understand: contact this server")) ask_server(g_address), g_scroll = true;
        } else if (!q.ok) {
            ImGui::Text("Can't ask the server: %s", q.why.c_str());
            if (ImGui::Button("Try again")) ask_server(g_address);
        } else {
            ImGui::Separator();
            ImGui::Text("%s (%s)", q.info.name.c_str(), q.info.open ? "public: anyone can join" : "private: needs the secret");
            ImGui::Text("Operator's contact: %s", q.info.contact.empty() ? "none given" : q.info.contact.c_str());
            ImGui::TextUnformatted(q.info.approval ? "The operator checks new bottles before others see them."
                                                   : "New bottles are shown to others without a check.");
            ImGui::Text("Server key: %.16s", q.fingerprint.c_str());
            if (!q.join_why.empty()) ImGui::Text("Can't join: %s", q.join_why.c_str());
        }
        // the buttons stay above the rules, which can be long
        if (answered && q.ok) {
            if (q.joining) ImGui::TextUnformatted("Joining...");
            else if (ImGui::Button("Join and send through this server")) trim(g_secret), join(g_secret);
            ImGui::SameLine();
        } else {
            ImGui::SameLine();
        }
        if (ImGui::Button("Cancel")) g_asking = false, cancel_query();
        if (g_scroll && (answered || !q.busy)) ImGui::SetScrollHereY(1.0f), g_scroll = !answered;
        if (answered && q.ok) ImGui::Text("Rules: %s", q.info.rules.empty() ? "none given" : q.info.rules.c_str());
    }
    if (!s.message.empty()) ImGui::Text("Last: %s", s.message.c_str());

    ImGui::Separator();
    const auto list = received();
    ImGui::Text("Bottles received: %d", (int)list.size());
    if (active()) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Check now")) refresh();
    }
    for (const auto& p : list) {
        ImGui::PushID(p.id.c_str());
        ImGui::Spacing();
        ImGui::Text("%s%s%s: %s%s", p.name.c_str(), p.topic.empty() ? "" : " at ", p.topic.c_str(), p.text.c_str(),
                    p.image.empty() ? "" : " [pictograph]");
        if (ImGui::SmallButton("Report to the operator")) report(p.id, "reported from the game");
        if (reported(p.id)) {
            ImGui::SameLine();
            ImGui::TextDisabled("reported");
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Hide this sender")) hide_sender(p.author);
        ImGui::PopID();
    }
    if (hidden_count()) {
        ImGui::Text("Hidden senders: %d", hidden_count());
        ImGui::SameLine();
        if (ImGui::SmallButton("Show all again")) unhide_all();
    }
    ImGui::PopTextWrapPos();
}
}  // namespace

void register_tab() {
    overlay::ext::Tab t;
    t.id = "bottles";
    t.name = "Bottles";
    t.draw = draw;
    overlay::ext::add_tab(t);
}
}  // namespace mods::bottles::ui
