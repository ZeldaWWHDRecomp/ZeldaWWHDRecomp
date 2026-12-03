// What the Delivery Bag says about a quest's sealed letter (A or a touch on it): the item menu's Info
// box, as the game shows it for its own items on the TV (A: "Info"): the cream box with the wind
// swirls, the item's name in the bordered menu font and its description in the message font, both
// centred; the letter's name and description come from the quest's manifest. Pure code: input in,
// draw commands out; unit-tested in runtime/tools/story_notebook_test.cpp.
//
// The port draws the box (with the menu's own Info box art and fonts) rather than opening the game's:
// in the GamePad's item menu the game has no Info for its bag items (a touch picks the item up for
// X, Y or R), and the TV menu fills its Info box from the game's item tables by item number, which
// have no entry for a port item.
#pragma once
#include "story_notebook_page.h"

namespace story_notebook {

class Caption {
public:
    // the window (1280 x 720 page units)
    // the window (1280 x 720 page units): where and how large the game's Info box is (W_TextBase_00)
    static constexpr float kW = 740, kH = 276, kX = (1280 - kW) / 2, kY = 230;
    static constexpr uint32_t kTitle = 0xFFFFFFFF, kBody = 0x2E2E2AFF;

    bool open() const { return open_; }
    const std::string& title() const { return title_; }
    void show(std::string title, std::string text) {
        title_ = std::move(title), text_ = std::move(text);
        open_ = true;
        last_ = ~0u;  // the A (or touch) that opened it does nothing
        touched_ = true;
        opening_ = 0, press_b_ = 1;
    }
    void hide() { open_ = false; }
    void tick(float dt) {
        dt = std::clamp(dt, 0.0f, 0.1f);
        opening_ = std::min(1.0f, opening_ + dt / 0.18f);
        press_b_ = std::min(1.0f, press_b_ + dt / 0.16f);
        ticked_ = true;
    }
    // B, A or a tap closes it (the game's caption closes the same way)
    Sound input(const PadInput& pad) {
        if (!open_) return Sound::None;
        if (last_ == ~0u) last_ = pad.buttons;
        const uint32_t pressed = pad.buttons & ~last_;
        last_ = pad.buttons;
        const bool tap = pad.touch && !touched_;
        touched_ = pad.touch;
        if (pressed & kPadB) press_b_ = 0;
        if ((pressed & (kPadA | kPadB)) || tap) {
            open_ = false;
            return Sound::Close;
        }
        return Sound::None;
    }
    // shade: the picture behind it goes dark (it has the controller then)
    std::vector<Command> draw(bool shade_behind = true) const {
        std::vector<Command> out;
        if (!open_) return out;
        const float t = ticked_ ? opening_ : 1.0f, fade = std::min(1.0f, t * 1.6f);
        Command shade;
        shade.kind = Command::Rect, shade.x = -400, shade.y = -200, shade.w = 2080, shade.h = 1120;
        shade.rgba = (kShade & 0xFFFFFF00u) | uint32_t(float(kShade & 0xFF) * 0.6f * fade);
        if (shade_behind) out.push_back(shade);
        const size_t from = out.size();
        out.push_back(box("nb:info", kX, kY, kW, kH));
        const std::string title = fit(title_, 40, kW - 80);
        out.push_back(text(kX + (kW - text_width(bold(title), 40)) / 2, kY + 26, 40, kTitle, bold(title)));
        const std::vector<std::string> lines = wrap(text_, 30, kW - 90, 3, kMessage);
        float y = kY + 92 + (3 - float(lines.size())) * 19;
        for (const std::string& l : lines) {
            out.push_back(text(kX + (kW - text_width(message(l), 30)) / 2, y, 30, kBody, message(l)));
            y += 38;
        }
        // the prompt: B (or A, or a tap) closes it
        const float size = 32, w = size + 6 + text_width("Back", size * 0.8f);
        const float px = kX + kW - 30 - w, py = kY + kH + 12;
        const size_t prompt_from = out.size();
        out.push_back(text(px, py, size, kWhite, "\xEE\x80\x81"));
        out.push_back(text(px + size + 6, py + size * 0.1f, size * 0.8f, kWhite, bold("Back")));
        if (ticked_ && press_b_ < 1.0f) transform(out, prompt_from, px + size / 2, py + size / 2, 1.0f - 0.1f * std::sin(press_b_ * 3.14159265f), 0, 0, 1);
        const float s = 0.9f + 0.1f * (1.0f - (1.0f - t) * (1.0f - t));
        transform(out, from, kX + kW / 2, kY + kH / 2, s, 0, 0, fade);
        return out;
    }

private:
    static Command text(float x, float y, float size, uint32_t rgba, std::string s) {
        Command c;
        c.kind = Command::Text, c.x = x, c.y = y, c.size = size, c.rgba = rgba, c.text = std::move(s);
        return c;
    }
    static Command box(const char* name, float x, float y, float w, float h) {
        Command c;
        c.kind = Command::Picture, c.x = x, c.y = y, c.w = w, c.h = h, c.rgba = 0xFFFFFFFF;
        c.text = std::string(name) + "@" + std::to_string(int(std::lround(w))) + "x" + std::to_string(int(std::lround(h)));
        return c;
    }
    bool open_ = false, touched_ = false, ticked_ = false;
    uint32_t last_ = 0;
    float opening_ = 1, press_b_ = 1;
    std::string title_, text_;
};

// The caption of an item Link was just given in play (story_items.h present). The game goes on around it, so it leaves
// Link to the player: only a new press of A or B, or a tap, is its own (it closes it, and the game doesn't see that
// press), everything else goes to the game. It is smaller, at the top between the hearts and the buttons, goes by itself
// after a few seconds and waits, out of sight, while `waits` (an event of the game runs, a page has the controller).
class ItemNote {
public:
    static constexpr float kScale = 0.7f, kTop = 14;  // the box's scale and upper edge (1280 x 720 page units)
    static constexpr float kFade = 0.3f;              // its last part, in seconds

    // long enough to read: 4 s for a few words, 8 s for a full description
    static float seconds(const std::string& text) { return std::clamp(3.0f + float(text.size()) / 25.0f, 4.0f, 8.0f); }
    bool open() const { return caption_.open(); }
    bool drawn() const { return open() && !waits_; }
    void show(const std::string& title, const std::string& text) {
        caption_.show(title, text);
        left_ = seconds(text), waits_ = false;
    }
    void hide() { caption_.hide(); }
    // One controller read. Sound::Close when the player closed it.
    Sound step(const PadInput& pad, bool waits, float dt) {
        const uint32_t pressed = pad.buttons & ~last_ & (kPadA | kPadB);
        const bool tap = pad.touch && !touched_;
        last_ = pad.buttons, touched_ = pad.touch;
        taken_ &= pad.buttons, taken_touch_ = taken_touch_ && pad.touch;
        waits_ = waits;
        if (!drawn()) return Sound::None;
        if (pressed || tap) {
            taken_ |= pressed, taken_touch_ = tap;
            hide();
            return Sound::Close;
        }
        caption_.tick(dt);
        if ((left_ -= dt) <= 0) hide();
        return Sound::None;
    }
    // the press or touch that closed it, until it is let go: not the game's
    uint32_t taken() const { return taken_; }
    bool takes_touch() const { return taken_touch_; }
    std::vector<Command> draw() const {
        if (!drawn()) return {};
        std::vector<Command> out = caption_.draw(false);
        constexpr float cx = Caption::kX + Caption::kW / 2, cy = Caption::kY + Caption::kH / 2;
        transform(out, 0, cx, cy, kScale, 0, kTop + Caption::kH * kScale / 2 - cy, std::min(1.0f, left_ / kFade));
        return out;
    }

private:
    Caption caption_;
    float left_ = 0;
    bool waits_ = false, touched_ = false, taken_touch_ = false;
    uint32_t last_ = 0, taken_ = 0;
};

}  // namespace story_notebook
