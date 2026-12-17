// Graphics > Anti-aliasing (#1033, #1056): its choices, the order they are shown in and their saved form, as pure
// code for the tests (runtime/tools/game_settings_page_test.cpp). The renderer side is in renderer.h / renderer.cpp.
//
// Original: the game's own FXAA (its render step "FXAA", game_fxaa.cpp), as on the Wii U; the default.
// Off: no smoothing at all, the game's FXAA pass neither. FXAA, SMAA, Temporal: the port's, instead of the game's.
//
// Saved: the booleans fxaa, smaa and taa (since #1033) and aaOff (#1056: Off). Before #1056 "Off" (all three 0)
// still showed the game's FXAA, which is now Original: a file without aaOff loads such a setting as Original, the
// picture it showed. An older version reads the three booleans as before and ignores aaOff (Off there: Original).
#pragma once

namespace render {

// (the numbers of the first four predate #1056; nothing saves them)
enum AaMode : int { kAaOff = 0, kAaFxaa = 1, kAaSmaa = 2, kAaTemporal = 3, kAaOriginal = 4, kAaModes = 5 };

namespace aa {

// the order the menus show (and key 8 goes round in)
inline constexpr int kShown[kAaModes] = {kAaOriginal, kAaOff, kAaFxaa, kAaSmaa, kAaTemporal};
inline constexpr const char* kShownNames[kAaModes] = {"Original", "Off", "FXAA", "SMAA", "Temporal (experimental)"};

inline int shown_index(int mode) {
    for (int i = 0; i < kAaModes; i++)
        if (kShown[i] == mode) return i;
    return 0;
}
inline int mode_of_shown(int index) { return index >= 0 && index < kAaModes ? kShown[index] : kAaOriginal; }
inline const char* name(int mode) { return kShownNames[shown_index(mode)]; }

// the game's own FXAA pass smooths the picture (else it runs without finding an edge)
inline bool game_fxaa(int mode) { return mode == kAaOriginal; }

// the next choice in the shown order that this renderer has
inline int next(int mode, bool fxaa, bool smaa, bool taa) {
    int i = shown_index(mode);
    for (int n = 0; n < kAaModes; n++) {
        i = (i + 1) % kAaModes;
        const int m = kShown[i];
        if ((m == kAaFxaa && !fxaa) || (m == kAaSmaa && !smaa) || (m == kAaTemporal && !taa)) continue;
        return m;
    }
    return kAaOriginal;
}

// the saved keys of a mode
struct Saved {
    bool aaOff, fxaa, smaa, taa;
};
inline Saved saved(int mode) { return {mode == kAaOff, mode == kAaFxaa, mode == kAaSmaa, mode == kAaTemporal}; }

// the mode the saved keys give, each -1 when not saved (or its environment variable wins): the part not saved keeps
// `current` (the start-up choice, environment variables included). The highest wins: Temporal, SMAA, FXAA, then Off
// or Original.
inline int loaded(int current, int aaOff, int fxaa, int smaa, int taa) {
    const bool off = aaOff >= 0 ? aaOff != 0 : current == kAaOff;
    const bool fx = fxaa >= 0 ? fxaa != 0 : current == kAaFxaa;
    const bool sm = smaa >= 0 ? smaa != 0 : current == kAaSmaa;
    const bool ta = taa >= 0 ? taa != 0 : current == kAaTemporal;
    return ta ? kAaTemporal : sm ? kAaSmaa : fx ? kAaFxaa : off ? kAaOff : kAaOriginal;
}

}  // namespace aa
}  // namespace render
