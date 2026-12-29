#include "layout.h"

#include <algorithm>

namespace gamepad {

Rect fit_gamepad(float w, float h, float top) {
    const float room = std::max(0.0f, h - top);
    float gw = w, gh = w / kGamePadAspect;
    if (gh > room) {
        gh = room;
        gw = room * kGamePadAspect;
    }
    return {(w - gw) / 2, top + (room - gh) / 2, gw, gh};
}

void to_gamepad(const Rect& a, float px, float py, float* tx, float* ty) {
    *tx = a.w > 0 ? std::clamp((px - a.x) / a.w, 0.0f, 1.0f) : 0;
    *ty = a.h > 0 ? std::clamp((py - a.y) / a.h, 0.0f, 1.0f) : 0;
}

Rect Keypad::key(int i) const {
    const float kw = area.w / 3, kh = area.h / 4, gap = std::min(kw, kh) * 0.08f;
    const int col = i % 3, row = i / 3;
    return {area.x + col * kw + gap / 2, area.y + row * kh + gap / 2, kw - gap, kh - gap};
}

int Keypad::hit(float px, float py) const {
    for (int i = 0; i < kKeys; i++)
        if (key(i).contains(px, py)) return i;
    return -1;
}

const char* Keypad::label(int i) {
    static const char* kLabels[kKeys] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "Delete", "0", "New code"};
    return i >= 0 && i < kKeys ? kLabels[i] : "";
}

bool CodeEntry::press(int key) {
    if (key == Keypad::kDelete) {
        if (!digits.empty() && digits.size() < 6) digits.pop_back();
        return false;
    }
    if (digits.size() >= 6) return false;  // sent: wait for the answer
    if (key >= 0 && key <= 8) digits += char('1' + key);
    else if (key == Keypad::kZero) digits += '0';
    else return false;
    return digits.size() == 6;
}

bool mouse_touches(bool handheld, bool gamescope) { return !handheld || gamescope; }

}  // namespace gamepad
