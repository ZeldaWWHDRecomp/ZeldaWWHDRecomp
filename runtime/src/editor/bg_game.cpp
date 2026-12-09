// SPDX-License-Identifier: MPL-2.0
#include "bg_game.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <system_error>

namespace editor::bg_game {
namespace fs = std::filesystem;

std::string quote_argument(const std::string& arg) {
    std::string out = "\"";
    size_t slashes = 0;
    for (char ch : arg) {
        if (ch == '\\') {
            ++slashes;
            continue;
        }
        out.append(slashes * (ch == '"' ? 2 : 1), '\\');
        slashes = 0;
        if (ch == '"') out += '\\';
        out += ch;
    }
    out.append(slashes * 2, '\\');
    return out + '"';
}

std::string command_line(const std::vector<std::string>& args) {
    std::string out;
    for (const auto& a : args) {
        if (!out.empty()) out += ' ';
        out += quote_argument(a);
    }
    return out;
}

std::string environment_block(const std::map<std::string, std::string>& env) {
    std::vector<std::pair<std::string, std::string>> sorted(env.begin(), env.end());
    auto upper = [](std::string s) {
        for (char& c : s) c = char(std::toupper(static_cast<unsigned char>(c)));
        return s;
    };
    std::stable_sort(sorted.begin(), sorted.end(), [&](const auto& a, const auto& b) { return upper(a.first) < upper(b.first); });
    std::string block;
    for (const auto& [k, v] : sorted) {
        if (k.empty() || k.find('=') != std::string::npos) continue;  // not a variable Windows can hold
        block += k + "=" + v;
        block += '\0';
    }
    if (block.empty()) block += '\0';
    block += '\0';
    return block;
}

std::vector<Planned> plan_manager(const std::vector<Entry>& entries, bool windows) {
    std::vector<Planned> out;
    for (const auto& e : entries) {
        Planned p{e.name};
        if (e.name == "Data") p.how = Share::kSkip;
        else if (!e.directory || e.name == "profiles.json") p.how = Share::kCopy;
        else p.how = windows ? Share::kJunction : Share::kSymlink;
        out.push_back(p);
    }
    return out;
}

const char* share_name(Share s) {
    switch (s) {
    case Share::kSkip: return "skip";
    case Share::kCopy: return "copy";
    case Share::kSymlink: return "symlink";
    case Share::kJunction: return "junction";
    }
    return "?";
}

CloneResult clone_tree(const fs::path& from, const fs::path& to, bool hard_links, const std::vector<std::string>& skip) {
    CloneResult r;
    const auto t0 = std::chrono::steady_clock::now();
    std::error_code ec;
    fs::create_directories(to, ec);
    for (auto it = fs::recursive_directory_iterator(from, fs::directory_options::skip_permission_denied, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec)) {
        const fs::path rel = fs::relative(it->path(), from, ec);
        if (ec) break;
        if (it.depth() == 0 && std::find(skip.begin(), skip.end(), rel.string()) != skip.end()) {
            if (it->is_directory()) it.disable_recursion_pending();
            continue;
        }
        const fs::path dest = to / rel;
        if (it->is_directory()) {
            fs::create_directories(dest, ec);
            ec.clear();
            continue;
        }
        if (!it->is_regular_file()) continue;
        r.files++;
        std::error_code fe;
        if (fs::exists(dest, fe)) continue;  // kept from the last start
        const uint64_t size = fs::file_size(it->path(), fe);
        bool done = false;
        if (hard_links) {
            fs::create_hard_link(it->path(), dest, fe);
            if (!fe) done = true, r.linked++;
            fe.clear();
        }
        if (!done) {
            fs::copy_file(it->path(), dest, fs::copy_options::skip_existing, fe);
            if (fe) r.failed++;
            else r.copied++, r.bytes += size;
        }
    }
    r.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return r;
}

std::string report_text(const std::vector<Step>& steps, bool finished) {
    std::string out;
    bool all = true;
    for (const auto& s : steps) {
        char head[64];
        std::snprintf(head, sizeof head, "%-6s %8.0f ms  ", s.ok ? "OK" : "FAILED", s.ms);
        out += head + s.what + (s.detail.empty() ? std::string() : "  " + s.detail) + "\n";
        all = all && s.ok;
    }
    if (!all) out += "The background game did not work here: see the first FAILED step.\n";
    else out += finished ? "The background game works here.\n" : "Still running...\n";
    return out;
}

}  // namespace editor::bg_game
