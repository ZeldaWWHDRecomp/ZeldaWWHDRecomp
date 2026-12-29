// SPDX-License-Identifier: MPL-2.0
#include "mod_hud_font.h"
#include <algorithm>
#include <set>

namespace mod_hud_font {
bool right_to_left(uint32_t cp) {
    return (cp >= 0x0590 && cp <= 0x08FF) || (cp >= 0xFB1D && cp <= 0xFDFF) || (cp >= 0xFE70 && cp <= 0xFEFF);
}

void Fonts::now(int slot, uint32_t current) {
    if (source[slot] == current && face[slot].glyphs.size() <= kMaxGlyphs) return;
    if (source[slot]) face[slot] = {}, revision[slot]++;
    source[slot] = current;
}
void Fonts::forget() {
    for (int slot = 0; slot < 2; slot++) face[slot] = {}, source[slot] = 0, revision[slot]++;
}
void Mod::rest() {
    if (idle < kIdle && ++idle == kIdle)
        for (auto& a : atlas) a.clear();
}

bool Fonts::has(uint32_t which, const std::string& line, const Reader& read) {
    const int slot = which == kMessage ? 1 : 0;
    font::Face& f = face[slot];
    const std::vector<uint32_t> cps = font::codes(line);
    for (uint32_t cp : cps)  // control characters, the private use area (the game's button pictures, styles), no character
        if (cp < 0x20 || (cp >= 0xE000 && cp <= 0xF8FF) || cp == 0xFFFD || right_to_left(cp)) return false;
    std::vector<uint32_t> want;
    f.wanted(line, want);
    if (!want.empty()) {
        if (!read || !read(slot, want, f)) return false;
        revision[slot]++;
    }
    return f.ready() && std::all_of(cps.begin(), cps.end(), [&](uint32_t cp) { return f.glyphs.count(cp) != 0; });
}

float Fonts::width(uint32_t which, const std::string& line, const Reader& read) {
    if (!known(which) || line.empty() || line.size() > kMaxLineBytes || !has(which, line, read)) return 0;
    const font::Face& f = face[which == kMessage ? 1 : 0];
    return float(font::Atlas::line_width(line, f, nullptr, f.cell_height)) * kScale / float(f.cell_height);
}

bool resolve(std::vector<Command>& commands, Fonts& fonts, Mod& mod, const Reader& read, float pixels) {
    if (std::none_of(commands.begin(), commands.end(), [](const Command& c) { return c.font != 0; })) return true;
    mod.idle = 0;
    bool fits = true;
    std::set<std::string> lines;  // the different ones so far
    std::vector<Command> out;
    out.reserve(commands.size() + kMaxLines);
    for (Command& c : commands) {
        const uint32_t which = c.font;
        c.font = 0;
        if (c.kind != Command::Text || !known(which) || !(c.size > 0)) {
            out.push_back(std::move(c));
            continue;
        }
        // one element may have several lines, as in the port's font; all of them in the game's font or none
        std::vector<Command> parts;
        std::set<std::string> added;
        bool usable = true;
        float y = c.y;
        for (size_t at = 0; usable && at <= c.text.size();) {
            const size_t end = std::min(c.text.find('\n', at), c.text.size());
            if (end > at) {
                Command line = c;
                line.text = c.text.substr(at, end - at), line.y = y, line.font = which;
                const std::string key = char(which) + font::key_of(line, kScale, pixels);
                if (!lines.count(key)) added.insert(key);
                usable = line.text.size() <= kMaxLineBytes && lines.size() + added.size() <= kMaxLines;
                if (!usable) fits = false;
                usable = usable && fonts.has(which, line.text, read);
                line.text = font::kLetters + line.text;  // the mod draws its own outline or none
                parts.push_back(std::move(line));
            }
            y += c.size;
            at = end + 1;
        }
        if (!usable) {
            out.push_back(std::move(c));
            continue;
        }
        lines.merge(added);
        std::move(parts.begin(), parts.end(), std::back_inserter(out));
    }
    static const font::Prompts prompts{};
    for (int slot = 0; slot < 2; slot++) {
        const uint32_t which = slot ? kMessage : kMenu;
        std::vector<Command> mine;
        for (const Command& c : out)
            if (c.font == which) mine.push_back(c);
        if (mine.empty()) continue;
        mod.atlas[slot].update(font::lines_of(mine, kScale, pixels), fonts.face[slot], nullptr, nullptr, prompts, fonts.revision[slot], 1.0f, kBudget, kPages);
        std::vector<Command> drawn;
        for (Command& c : out) {
            if (c.font != which) {
                drawn.push_back(std::move(c));
                continue;
            }
            c.font = 0;
            for (Command& p : font::to_pictures({c}, &mod.atlas[slot], kScale, pixels)) drawn.push_back(std::move(p));
        }
        out = std::move(drawn);
    }
    commands = std::move(out);
    return fits;
}
}  // namespace mod_hud_font
