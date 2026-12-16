// Where things are on the handheld's screen (pixels): the GamePad screen area, kept at the picture's shape
// (854 x 480, as android-gamepad's PictureView), and the number pad for the pairing code.
#pragma once
#include <string>

namespace gamepad {

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

constexpr float kGamePadAspect = 854.0f / 480.0f;

// the largest GamePad-shaped area in w x h below a bar of `top` pixels, centred
Rect fit_gamepad(float w, float h, float top);
// a point in the area as the GamePad's touch screen (0..1 from its top left), held at the edges
void to_gamepad(const Rect& area, float px, float py, float* tx, float* ty);
// whether a mouse click is a touch: on a handheld only under gamescope (Steam's Game Mode), which turns a
// finger into a click; in a desktop Steam's layout makes a mouse of a stick, so there only fingers touch
bool mouse_touches(bool handheld, bool gamescope);

// The pairing code: 1-9, then Delete, 0, New code (four rows of three), centred in `area`.
struct Keypad {
    static constexpr int kDelete = 9, kZero = 10, kNewCode = 11, kKeys = 12;
    Rect area;
    Rect key(int i) const;
    int hit(float px, float py) const;  // the key under the point, -1 for none
    static const char* label(int i);
};

// The digits typed so far; the code goes out as soon as the sixth is in (as on Android).
struct CodeEntry {
    std::string digits;
    // a key of the keypad; true: six digits, send them now (they stay shown until clear())
    bool press(int key);
    void clear() { digits.clear(); }
};

}  // namespace gamepad
