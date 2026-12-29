// Pure pane policy shared by the guest hooks and their synthetic tests.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace aspect::panes {
struct Transform { float x, y, sx, sy; };

// ---- How a TV (or AYN Thor DRC) layout's panes follow another screen shape. kx, ky: how many
// times wider and taller the screen is than 16:9 (one of them is 1); 640*(kx-1) and 360*(ky-1) are
// the extra half width and half height. Every rule below is written in those terms, so one table
// holds at any aspect ratio.

// An anchor moves a pane with the screen edges: x -1 left, +1 right; y -1 bottom, +1 top; 0 stays.
struct Anchor { float x, y; };
inline constexpr Anchor kTop{0, 1}, kBottom{0, -1}, kTopLeft{-1, 1}, kRight{1, 0}, kLeft{-1, 0};
inline Transform shift(Anchor a, float x, float y, float sx, float sy, float kx, float ky) {
    return {x + a.x * 640 * (kx - 1), y + a.y * 360 * (ky - 1), sx, sy};
}
// The HUD's anchor: whichever edges the pane sits near, beyond 300 (200) units from the centre. By
// position rather than per pane, because the message window moves itself between its top and
// bottom places.
inline Anchor anchor_at(float x, float y) {
    return {x <= -300 ? -1.0f : x >= 300 ? 1.0f : 0.0f, y <= -200 ? -1.0f : y >= 200 ? 1.0f : 0.0f};
}
// A pane the game slides between two places with an animation, anchored differently at each: the
// anchor blends with its progress from y0 to y1.
struct Slide { float y0; Anchor a0; float y1; Anchor a1; };
inline Transform slide(const Slide& s, float x, float y, float sx, float sy, float kx, float ky) {
    float t = std::clamp((y - s.y0) / (s.y1 - s.y0), 0.0f, 1.0f);
    return shift({s.a0.x + t * (s.a1.x - s.a0.x), s.a0.y + t * (s.a1.y - s.a0.y)}, x, y, sx, sy, kx, ky);
}
// Full-screen panes stretch only as far as they must to cover the expanded screen: a 1280x720
// background by exactly kx, ky; a larger one less, or not at all while it still covers (the
// telescope's circular W_Wipe_00 is 1716x1716: its circle stays round at 16:10 and 21:9).
inline float cover(float k, float native, float size) {
    return size > 0 ? std::max(1.0f, k * std::min(1.0f, native / size)) : k;
}
// A bar framing the native screen from one side grows out to the new edge. Its origin sits on that
// edge, so scale grows from there. w, h: its scaled size.
enum class Side { Top, Bottom, Left, Right };
inline Transform extend(Side e, float x, float y, float sx, float sy, float w, float h, float kx, float ky) {
    Transform t{x,y,sx,sy};
    float dx = 640*(kx-1), dy = 360*(ky-1);
    if (e == Side::Top || e == Side::Bottom) {
        if (h > 0) t.sy *= (h + dy) / h;
        t.y += e == Side::Top ? dy : -dy;
        t.sx *= kx;  // centred, full width
    } else {
        if (w > 0) t.sx *= (w + dx) / w;
        t.x += e == Side::Right ? dx : -dx;
    }
    return t;
}

enum class Rule {
    Hud,        // follows the edges it sits near (anchor_at)
    Anchored,   // follows fixed edges (PaneRule::anchor)
    Slide,      // PaneRule::path
    Fill,       // stretched to cover the screen; only a leaf at the centre covering 1280x720
    FillY,      // grown vertically to cover the taller (Vert+) screen; keeps its width (a window frame)
    Frame,      // grows out from PaneRule::side; only a leaf
    Offset,     // moved by a fixed translation (dx, dy) — hand-tuned map-screen element
    Scale,      // scaled uniformly by a fixed factor + optional offset
    Projected,  // its position scales with the screen: placed at an actor's projected position
    Marker,     // not moved itself: marks its layout's root as placed at an actor (the root scales)
};
enum class Where { RootChild, Any };  // a child of the layout's root, or any pane below the root
struct PaneRule {
    std::string_view name;
    Where where;
    Rule rule;
    std::string_view child = {};      // only while the pane has a direct child of this name
    float min_y = -1e9f;              // only while the pane is at least this high
    Anchor anchor = {};
    Slide path = {};
    Side side = Side::Top;
    float dx = 0.0f, dy = 0.0f;       // Rule::Offset / Rule::Scale
    float scale = 1.0f;               // Rule::Scale (uniform when scale_y == 0)
    bool drc_only = false;            // only applied on a GamePad (DRC) layout in AYN Thor mode
    std::string_view not_parent = {}; // skipped when direct parent has this name
    float min_x = -1e9f;              // only while x >= min_x
    float max_x = 1e9f;               // only while x <= max_x
    float max_y = 1e9f;               // only while y <= max_y
    float scale_y = 0.0f;             // optional non-uniform Y scale for soft background panes
};
constexpr PaneRule hud(std::string_view n, std::string_view child = {}) { return {n, Where::RootChild, Rule::Hud, child}; }
constexpr PaneRule anchored(std::string_view n, Anchor a, float min_y = -1e9f) { return {n, Where::Any, Rule::Anchored, {}, min_y, a}; }
constexpr PaneRule fill(std::string_view n) { return {n, Where::Any, Rule::Fill}; }
constexpr PaneRule frame(std::string_view n, Side s) { return {n, Where::Any, Rule::Frame, {}, -1e9f, {}, {}, s}; }
constexpr PaneRule projected(std::string_view n, Where w = Where::RootChild) { return {n, w, Rule::Projected}; }
constexpr PaneRule marker(std::string_view n) { return {n, Where::Any, Rule::Marker}; }

// AYN Thor DRC-only rule helpers (never affect TV layouts at any aspect ratio).
constexpr PaneRule drc_fill(std::string_view n) {
    return {n, Where::Any, Rule::Fill, {}, -1e9f, {}, {}, Side::Top, 0.0f, 0.0f, 1.0f, true};
}
constexpr PaneRule drc_filly(std::string_view n, std::string_view not_parent = {}) {
    return {n, Where::Any, Rule::FillY, {}, -1e9f, {}, {}, Side::Top, 0.0f, 0.0f, 1.0f, true, not_parent};
}
constexpr PaneRule drc_anchored(std::string_view n, Anchor a, float min_y = -1e9f) {
    return {n, Where::Any, Rule::Anchored, {}, min_y, a, {}, Side::Top, 0.0f, 0.0f, 1.0f, true};
}
constexpr PaneRule drc_offset(std::string_view n, float dx, float dy,
                              float min_y = -1e9f, float min_x = -1e9f, float max_x = 1e9f, float max_y = 1e9f,
                              std::string_view not_parent = {}) {
    return {n, Where::Any, Rule::Offset, {}, min_y, {}, {}, Side::Top, dx, dy, 1.0f, true, not_parent, min_x, max_x, max_y};
}
constexpr PaneRule drc_scale(std::string_view n, float s, float dx = 0.0f, float dy = 0.0f,
                             float min_x = -1e9f, float max_x = 1e9f, float min_y = -1e9f, float max_y = 1e9f,
                             std::string_view not_parent = {}, float sy = 0.0f) {
    return {n, Where::Any, Rule::Scale, {}, min_y, {}, {}, Side::Top, dx, dy, s, true, not_parent, min_x, max_x, max_y, sy};
}
// Uniformly scales a sibling pane around (src_cx, src_cy) and moves that pivot to (dst_cx, dst_cy),
// given the pane's authored local position (x0, y0). Preserves exact alignment across rotated and
// edge-origin panes.
constexpr PaneRule drc_group(std::string_view n, float x0, float y0,
                             float src_cx, float src_cy, float s,
                             float dst_cx, float dst_cy,
                             std::string_view not_parent = {},
                             float min_y = -1e9f, float max_y = 1e9f,
                             float min_x = -1e9f, float max_x = 1e9f) {
    return drc_scale(n, s,
                     (x0 - src_cx) * (s - 1.0f) + (dst_cx - src_cx),
                     (y0 - src_cy) * (s - 1.0f) + (dst_cy - src_cy),
                     min_x, max_x, min_y, max_y, not_parent);
}

// Every pane of the HD layouts with a rule of its own. Anything else is content: it keeps its place
// in the 16:9 layout space, centred, and is clipped to it (menus stay centred).
inline constexpr PaneRule kRules[] = {
    // HUD at the screen edges (Main_00: hearts, magic, rupees, keys, boss gauge, arrows...; the
    // message windows' N_Position_00; timers)
    hud("N_TV_00"), hud("N_DRC_00"), hud("N_Default_00"), hud("N_HeartPos_01"), hud("L_Rupy_00"),
    hud("L_CompassClock_00"), hud("L_DungeonKey_00"), hud("N_SwimTimePos_00"), hud("L_BossHP_00"),
    hud("L_Arrow_00"), hud("L_BatteryVol1_00"), hud("L_RupySwordCounter_00"), hud("N_Position_00"),
    hud("N_Time_00"),
    // The action prompt at the bottom centre ("A Speak", CommandGuide_00): the game leaves it at its
    // authored 0,-247 rather than placing it at an actor.
    hud("L_CommandA_00"),
    // N_All_00 is a generic container name several layouts use, among them the message window's
    // choice box, whose cursor the game places from the drawn row positions (moving it misplaced the
    // Yes/No cursor at 16:10): only the button cluster (CommandGuide_00) and the place name
    // (PlaceName_00), told apart by their children.
    hud("N_All_00", "P_ZR_00"), hud("N_All_00", "T_PlaceName_00"),
    // The Telescope's and Pictograph Box's stick prompts ("Zoom", "Look Around") run along the top
    // beside the button cluster: they move up with it, so the X prompt stays below "Look Around".
    anchored("P_LStick_00", kTop), anchored("P_RStick_00", kTop),
    // The Wind Waker's conducting bar (BatonInput_00: the beat at y 321, the notes at 245). The message
    // window's own N_BatonSign_00 (MsgWindowEvent_00, a song's notes at -26) stays: hence the height.
    anchored("N_InputPoint_00", kTop, 200), anchored("N_BatonSign_00", kTop, 200),
    // The Auction (Auction_00): the A meter at -7,-280 is bottom HUD. The bid box slides
    // (Auction_00_PositionAuctionRupy) from above the message window at y -56, following it to the
    // bottom edge, to the top-left corner at y 295 while bidding.
    {"N_Meter_00", Where::Any, Rule::Hud},
    {"N_AuctionRupy_00", Where::Any, Rule::Slide, {}, -1e9f, {}, {-56, kBottom, 295, kTopLeft}},
    // The Pictograph Box's black frame (PictographBox_00): bars from the native screen's edges.
    frame("P_FramerT_00", Side::Top), frame("P_FrameB_00", Side::Bottom), frame("P_FrameL_00", Side::Left),
    frame("P_FramerR_00", Side::Right),
    // Full-screen backgrounds, filters and transition wipes. The pause pictures hold the captured
    // game picture, not the menu frame (PR #16).
    fill("PF_PauseTV_00"), fill("PF_PauseDRC_00"), fill("BootBase_00"), fill("BootDeco_00"), fill("P_Base_00"),
    fill("P_Base_01"), fill("PF_BG_00"), fill("P_BG_00"), fill("W_BG_00"), fill("P_NoDataBG_00"), fill("P_Dark_00"),
    fill("P_Dark_01"), fill("P_Light_00"), fill("P_Light_01"), fill("P_Wave00"), fill("P_Wave_01"),
    fill("P_OpeningPic_00"), fill("W_Wipe_00"), fill("P_BgPattern_00"), fill("W_Shutter_00"), fill("W_FadeWipe_00"),
    fill("W_FadeWipe_01"), fill("P_FadeWipe_00"),

    // ---- AYN Thor GamePad (DRC-only) rules ----
    // Full-height menu frames (MenuMap_00 1200x700 at 0,0; MenuItem_00 2480x700 at 640,0;
    // MenuMiiverse_00 1200x700 at 0,350; DungeonMap_00 1198x700 at 0,0).
    // DungeonMap_00 nests W_Base_00 and W_BaseGlowLine_00 under W_BaseEdgeShadow_00, so exclude
    // that parent to avoid double-stretching (ky^2). WarpMap_00 (695x640) is excluded by size.
    drc_filly("W_BaseEdgeShadow_00"),
    drc_filly("W_Base_00", "W_BaseEdgeShadow_00"),
    drc_filly("W_BaseGlowLine_00", "W_BaseEdgeShadow_00"),
    // MenuItem_00 dim masks behind open sub-panels (DRC-only so TV content clipping stays intact).
    drc_fill("P_ItemMask_00"),
    drc_fill("P_BagItemMask_00"),
    // Pause_00 top/bottom DRC vignette bars (1300x370 at y = +/-185, covering [0,+370] and [-370,0]):
    // stretch proportionally around Y = 0 so stage-load / pause dimming covers the full 31:27 height
    // with no hard horizontal cutoff across the top/bottom UI rows.
    drc_filly("P_PauseFrame_00"),
    drc_filly("P_PauseFrame_01"),
    // Standalone dragged item icon (BtnItemIcon_00 RootPane -> N_ItemIcon_00): keep its exact
    // pointer-tracked position, but mark it non-content on DRC so it is not clipped at Y = +/-360.
    {"N_ItemIcon_00", Where::RootChild, Rule::Offset, {}, -1e9f, {}, {}, Side::Top, 0.0f, 0.0f, 1.0f, true},
    // The ITEMS / MAP / BOTTLES tabs (MenuBtns_00): anchored near the top edge, scaling smoothly
    // with any Vert+ aspect ratio (at 31:27, 0.78 * 360 * (ky - 1) ~= +154 -> y = 484).
    drc_anchored("N_MenuBtn_00", {0.0f, 0.78f}),
    drc_anchored("N_MenuBtn_01", {0.0f, 0.78f}),
    drc_anchored("N_MenuBtn_02", {0.0f, 0.78f}),
    // MenuMap_00 left column: place-name banner and treasure-chart selector aligned cleanly with
    // the top of the 7x7 grid (+190). Gated by max_x = -300 so WarpMap_00 (-196) stays put.
    drc_offset("W_AreaNameBase_00", 0.0f, -40.0f, -1e9f, -1e9f, -300.0f),
    drc_offset("N_OpenDemo_00", 0.0f, -40.0f, -1e9f, -1e9f, -300.0f),
    drc_offset("W_TreMapBase_00", 0.0f, -46.0f),
    // Gated by max_x = -400: TreMap_00 (child layout inside L_TreMap_00) also has a pane named
    // N_TreMap_00 at (0,0); without the gate the chart preview would be shifted twice.
    drc_offset("N_TreMap_00", 0.0f, -46.0f, -1e9f, -1e9f, -400.0f),
    // MenuMap_00 top status bar (all three groups aligned at Y ~= +306 above the 7x7 grid):
    // 1) Right: compass rose + its surrounding decorative Hylian glyphs (P_DecoFont_00..12),
    //    centred at (+355, +306) clear of both the right edge and CommandGuide_00 (A/B).
    drc_offset("P_MapWindBase_00", -93.0f, 511.0f),
    drc_offset("P_MapWindBaseEdge_00", -93.0f, 511.0f), drc_offset("P_MapWindBaseEdge_01", -93.0f, 511.0f),
    drc_offset("P_MapWindBaseEdge_02", -93.0f, 511.0f), drc_offset("P_MapWindBaseEdge_03", -93.0f, 511.0f),
    drc_offset("P_MapWindBaseEdge_04", -93.0f, 511.0f), drc_offset("P_MapWindBaseEdge_05", -93.0f, 511.0f),
    drc_offset("P_MapWindBaseEdge_06", -93.0f, 511.0f), drc_offset("P_MapWindBaseEdge_07", -93.0f, 511.0f),
    // N_WindNow_00 is shared between MenuMap_00 (y 0) and ControlWind_00 (in-game overlay, y -169).
    // min_y = -100 moves only the map screen's rose.
    drc_offset("N_WindNow_00", -93.0f, 511.0f, -100.0f),
    drc_offset("T_DecoN_00", -93.0f, 511.0f), drc_offset("T_DecoE_00", -93.0f, 511.0f),
    drc_offset("T_DecoS_00", -93.0f, 511.0f), drc_offset("T_DecoW_00", -93.0f, 511.0f),
    drc_offset("P_DecoFont_00", -93.0f, 511.0f), drc_offset("P_DecoFont_01", -93.0f, 511.0f),
    drc_offset("P_DecoFont_02", -93.0f, 511.0f), drc_offset("P_DecoFont_03", -93.0f, 511.0f),
    drc_offset("P_DecoFont_04", -93.0f, 511.0f), drc_offset("P_DecoFont_05", -93.0f, 511.0f),
    drc_offset("P_DecoFont_06", -93.0f, 511.0f), drc_offset("P_DecoFont_07", -93.0f, 511.0f),
    drc_offset("P_DecoFont_08", -93.0f, 511.0f), drc_offset("P_DecoFont_09", -93.0f, 511.0f),
    drc_offset("P_DecoFont_10", -93.0f, 511.0f), drc_offset("P_DecoFont_11", -93.0f, 511.0f),
    drc_offset("P_DecoFont_12", -93.0f, 511.0f),
    // 2) Centre: chart/chest counters ("x49"), backing frame, and fishman button at (+10, +306),
    //    symmetrical with the compass above the 7x7 grid (centre +175).
    //    L_BtnFishMan_00 is gated by min_y = 100 so BtnMapBalloon_00's fishman (-33, 34) stays put.
    drc_offset("P_Tre_00", -438.0f, 302.0f), drc_offset("T_NumTre_00", -438.0f, 302.0f),
    drc_offset("P_TreChest_00", -438.0f, 302.0f), drc_offset("T_NumTreChest_00", -438.0f, 302.0f),
    drc_offset("P_TreBase_00", -438.0f, 302.0f), drc_offset("P_TreBase_01", -438.0f, 302.0f),
    drc_offset("P_TreBase_02", -438.0f, 302.0f),
    drc_offset("W_DecoFrame_00", -438.0f, 302.0f),
    drc_offset("L_BtnFishMan_00", -438.0f, 302.0f, 100.0f),
    // 3) Left: decorative stone stele + its Hylian inscription glyphs (P_DecoFont_15..29) centred
    //    at (-382, +308) right above the left column. P_DecoTriforce_00..02 are children of
    //    P_MapDeco_00 and inherit this transform automatically.
    drc_offset("P_MapDeco_00", -830.0f, 138.0f),
    drc_offset("P_DecoFont_15", -830.0f, 138.0f), drc_offset("P_DecoFont_16", -830.0f, 138.0f),
    drc_offset("P_DecoFont_17", -830.0f, 138.0f), drc_offset("P_DecoFont_18", -830.0f, 138.0f),
    drc_offset("P_DecoFont_19", -830.0f, 138.0f), drc_offset("P_DecoFont_20", -830.0f, 138.0f),
    drc_offset("P_DecoFont_21", -830.0f, 138.0f), drc_offset("P_DecoFont_22", -830.0f, 138.0f),
    drc_offset("P_DecoFont_23", -830.0f, 138.0f), drc_offset("P_DecoFont_24", -830.0f, 138.0f),
    drc_offset("P_DecoFont_25", -830.0f, 138.0f), drc_offset("P_DecoFont_26", -830.0f, 138.0f),
    drc_offset("P_DecoFont_27", -830.0f, 138.0f), drc_offset("P_DecoFont_28", -830.0f, 138.0f),
    drc_offset("P_DecoFont_29", -830.0f, 138.0f),
    // MenuMap_00 7x7 sea chart grid (L_Map_00 at (0,0)): scaled 1.30x and centred in the right
    // column below the status bar. Gated to (0,0) so WarpMap_00's L_Map_00 (-2,14) stays put.
    drc_scale("L_Map_00", 1.30f, 80.0f, -90.0f, -1.0f, 1.0f, -1.0f, 1.0f),

    // DungeonMap_00: centred 1.30x dungeon name banner at top, enlarged 1.24x dungeon map with
    // clean margins inside the parchment, and large 1.08x floor buttons + items on the left.
    drc_scale("W_NameBase_00", 1.30f, 335.0f, 174.0f),
    drc_scale("N_MapArea_00", 1.24f, -78.0f, -72.0f),
    // Soft translucent backing behind the floor list (no text/circles): trim width to stay clear
    // of both the left parchment border and the enlarged dungeon map.
    drc_scale("W_FloorBase_00", 0.68f, -90.0f, 15.0f, -1e9f, 1e9f, -1e9f, 1e9f, {}, 1.08f),
    drc_scale("W_Floor_00", 1.08f, -90.0f, -15.0f),
    drc_scale("N_LinkIcon_00", 0.84f, 21.0f, 0.0f),
    drc_scale("N_BossIcon_00", 0.88f, -12.0f, 0.0f),
    drc_scale("W_Line_00", 0.68f),
    drc_scale("N_Icon_00", 0.92f, -90.0f, -105.0f),

    // MenuItem_00 Page 1 (ITEMS):
    // Top full-width Y/X/R equip drop bar (not_parent excludes SlideAssistTV_00).
    drc_scale("L_IconSlideArea_00", 1.20f, -188.0f, 154.0f, -1e9f, 1e9f, -1e9f, 1e9f, "N_ScreenSize_00"),
    // Middle 15-item chevron grid scaled 1.18x around its authored centre (142, -92) -> (-10, +14).
    drc_group("W_ItemBase_00", 347.0f, -92.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("W_ItemBase_01", 44.0f, -92.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("W_ItemBase_02", -160.0f, -92.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("L_BtnItemIcon_00", -154.0f, 38.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f, "N_ScreenSize_00"),
    drc_group("L_BtnItemIcon_01", 54.0f, 38.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("L_BtnItemIcon_02", 216.0f, 38.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("L_BtnItemIcon_03", 344.0f, 38.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("L_BtnItemIcon_04", 472.0f, 38.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("L_BtnItemIcon_07", -208.0f, -98.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("L_BtnItemIcon_08", -8.0f, -98.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("L_BtnItemIcon_09", 172.0f, -98.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("L_BtnItemIcon_10", 300.0f, -98.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("L_BtnItemIcon_11", 428.0f, -98.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("L_BtnItemIcon_14", -150.0f, -234.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("L_BtnItemIcon_15", 50.0f, -234.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("L_BtnItemIcon_16", 220.0f, -234.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("L_BtnItemIcon_17", 348.0f, -234.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("L_BtnItemIcon_18", 476.0f, -234.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    // Bag sub-panel (follows the exact same chevron-grid affine transform) + description popup.
    drc_group("W_BagItemBase_00", 313.0f, -92.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("N_BagBaseArea_00", 347.0f, -92.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("N_BagBaseArea_01", 347.0f, -92.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("N_BagBaseArea_02", 347.0f, -92.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("P_ItemBagBaseGlow_00", 81.0f, 38.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("P_ItemBagBaseGlow_01", 21.0f, -98.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    drc_group("P_ItemBagBaseGlow_02", 77.0f, -234.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f),
    // Active bag icon drawn above the dim mask: placed by the game at whichever bag (01/08/15) was opened.
    drc_group("L_BtnItemIconFront_00", 54.0f, 38.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f, {}, -30.0f, 1e9f),
    drc_group("L_BtnItemIconFront_00", -8.0f, -98.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f, {}, -166.0f, -30.0f),
    drc_group("L_BtnItemIconFront_00", 50.0f, -234.0f, 142.0f, -92.0f, 1.18f, -10.0f, 14.0f, {}, -1e9f, -166.0f),
    drc_scale("W_TextBase_00", 1.10f, 0.0f, -10.0f),
    // Bottom-left Save / Options (gated so SequenceOption_00 / SequenceWindow_00 W_InFrame_00 stay put).
    drc_offset("W_InFrame_00", 109.0f, -477.0f, -1e9f, -1e9f, -200.0f, 1e9f, "N_All_01"),
    drc_offset("L_MenuSave_00", 109.0f, -477.0f),
    drc_offset("L_MenuOption_00", 109.0f, -477.0f),
    // Bottom-right 4 Bottles block relocated cleanly above the bottom parchment border.
    drc_group("W_ItemBase_03", -380.0f, -191.0f, -398.0f, -166.0f, 1.00f, 275.0f, -359.0f),
    drc_group("L_BtnItemIcon_05", -481.0f, -98.0f, -398.0f, -166.0f, 1.00f, 275.0f, -359.0f),
    drc_group("L_BtnItemIcon_06", -353.0f, -98.0f, -398.0f, -166.0f, 1.00f, 275.0f, -359.0f),
    drc_group("L_BtnItemIcon_12", -443.0f, -234.0f, -398.0f, -166.0f, 1.00f, 275.0f, -359.0f),
    drc_group("L_BtnItemIcon_13", -315.0f, -234.0f, -398.0f, -166.0f, 1.00f, 275.0f, -359.0f),

    // MenuItem_00 Page 2 (COLLECTION / QUEST STATUS, under N_All_00 at X + 1280):
    // Top row: Save/Options left + Description box right.
    drc_offset("W_InFrame_01", -15.0f, 170.0f),
    drc_offset("L_MenuSave_01", -15.0f, 170.0f),
    drc_offset("L_MenuOption_01", -15.0f, 170.0f),
    drc_offset("W_TextBase_01", 0.0f, 175.0f),
    // Middle centrepiece: Triforce & 3 Goddess Pearls scaled 1.45x and centred on screen.
    // Gated by min_x = 1000 so SaveData_00's L_Collection_00 (-250, -180) on File Details stays put.
    drc_group("W_CollectBase_01", 1108.0f, -192.0f, 1372.0f, -192.0f, 1.45f, 1280.0f, -55.0f),
    drc_group("L_Collection_00", 1372.0f, -200.0f, 1372.0f, -192.0f, 1.45f, 1280.0f, -55.0f, {}, -1e9f, 1e9f, 1000.0f),
    // Bottom-left Equipment icons (1.28x).
    drc_group("W_CollectBase_00", 1102.0f, -192.0f, 928.0f, -192.0f, 1.28f, 1055.0f, -355.0f),
    drc_group("L_BtnCollectIcon_00", 770.0f, -145.0f, 928.0f, -192.0f, 1.28f, 1055.0f, -355.0f),
    drc_group("L_BtnCollectIcon_01", 875.0f, -145.0f, 928.0f, -192.0f, 1.28f, 1055.0f, -355.0f),
    drc_group("L_BtnCollectIcon_02", 980.0f, -145.0f, 928.0f, -192.0f, 1.28f, 1055.0f, -355.0f),
    drc_group("L_BtnCollectIcon_03", 1085.0f, -145.0f, 928.0f, -192.0f, 1.28f, 1055.0f, -355.0f),
    drc_group("L_BtnCollectIcon_04", 823.0f, -250.0f, 928.0f, -192.0f, 1.28f, 1055.0f, -355.0f),
    drc_group("L_BtnCollectIcon_05", 928.0f, -250.0f, 928.0f, -192.0f, 1.28f, 1055.0f, -355.0f),
    drc_group("L_BtnCollectIconMask_00", 1033.0f, -250.0f, 928.0f, -192.0f, 1.28f, 1055.0f, -355.0f),
    // Bottom-right Heart Pieces & Sea Charts (1.28x).
    drc_group("W_CollectBase_02", 1642.0f, -192.0f, 1728.0f, -192.0f, 1.28f, 1565.0f, -355.0f),
    drc_group("L_BtnMenuHeart_00", 1728.0f, -160.0f, 1728.0f, -192.0f, 1.28f, 1565.0f, -355.0f),
    drc_group("L_BtnMapIcon_00", 1705.0f, -262.0f, 1728.0f, -192.0f, 1.28f, 1565.0f, -355.0f),

    // BatonSignList_00 (Wind Waker song list + touch conducting pad): spread rows vertically.
    drc_offset("W_SignBase_00", 0.0f, 120.0f),
    drc_offset("W_SignBase_01", 0.0f, 120.0f),
    drc_offset("W_SignBase_02", 0.0f, 49.0f),
    drc_offset("W_SignBase_05", 0.0f, 49.0f),
    drc_offset("W_SignBase_03", 0.0f, -22.0f),
    drc_offset("W_SignBase_04", 0.0f, -22.0f),
    drc_scale("N_SlideInput_00", 1.20f, 0.0f, 30.0f),

    // PictographList_00 (Picto Box album): enlarge photo carousel and lower counter/controls.
    drc_scale("N_PictographAll_00", 1.30f, 0.0f, 48.0f),
    drc_offset("N_NoData_00", 0.0f, 48.0f, 30.0f),
    drc_scale("N_ControlPad_00", 1.15f, 0.0f, -120.0f),
    drc_scale("N_Nnumber_00", 1.15f, 0.0f, -120.0f, -50.0f, 50.0f),

    // StartSequeneBG_00 (File Selection / Select Controller parchment & header, DRC draw pass only):
    // P_Base_00 / P_Base_01 already match Rule::Fill; stretch P_BaseSh_00 (1280x720, excludes
    // BtnSaveData_00's 1010x150 by size) and raise N_Header_00 near the top edge.
    drc_filly("P_BaseSh_00"),
    drc_anchored("N_Header_00", {0.0f, 0.78f}),

    // SequenceOption_00 (Options modal on DRC): enlarge and centre the panel nicely in 31:27.
    // Gated to x in [-65, -55] so no other N_All_01 is affected.
    drc_scale("N_All_01", 1.12f, 38.0f, -15.0f, -65.0f, -55.0f),

    // SequenceWindow_00 (Save / Confirm dialog on DRC): enlarge cleanly when child is N_BaseArea_00.
    {"N_All_01", Where::Any, Rule::Scale, "N_BaseArea_00", -1e9f, {}, {}, Side::Top, 0.0f, 0.0f, 1.16f, true},

    // WarpMap_00 (Ballad of Gales warp map on DRC): enlarge 1.30x centred horizontally.
    // Gated to x in [-75, -69] (only WarpMap_00 has N_All_00 at x = -72).
    drc_scale("N_All_00", 1.30f, -21.6f, 10.0f, -75.0f, -69.0f),

    // InformationDRC_00 ("Currently playing on TV." banner on DRC): scale 1.25x
    // at y = 0 and scale its OutAll.bflan slide-out Y (0 -> +500) by ky so it leaves the
    // taller 31:27 screen completely (+774.2, bottom edge +608 > +557.4) instead of remaining
    // parked near the top edge until restart.
    {"N_All_00", Where::RootChild, Rule::Scale, "W__InfoDRC_00", -1e9f, kTop, {}, Side::Top, 0.0f, 0.0f, 1.25f, true},

    // Placed at an actor's projected position, scaled with the screen: the game projects with the
    // camera's own (widened) projection and maps it to the 16:9 layout space. The Hero's Charm's enemy
    // gauge: in the HUD (Main_00) the game moves N_EnemyHP_00 inside the part L_EnemyHP_00, which
    // stays at 0,0 (measured at 16:10: the gauge then sits where it does at 16:9 relative to the
    // targeting arrow). Markers: layouts whose roots the game translates to an actor; a translated
    // root alone is not evidence of that (selectors and map floors translate theirs too).
    projected("L_EnemyHP_00"), projected("N_EnemyHP_00", Where::Any),
    marker("N_EnemyHP_00"), marker("T_CommandA_00"), marker("P_SetSeatASpecial_00"),
};

// The rule of a pane, nullptr for content (and for markers: is_marker). root_child: its parent is
// the layout's root; leaf: no children; x, y: its translation; w, h: its scaled size;
// has_child(name): whether it has a direct child of that name; drc: true for a DRC layout in AYN
// Thor mode; parent_name: name of the pane's direct parent (for not_parent guards).
template <class HasChild>
const PaneRule* rule_for(std::string_view name, bool root_child, bool leaf, float x, float y, float w, float h,
                         HasChild&& has_child, bool drc = false, std::string_view parent_name = {}) {
    for (const PaneRule& r : kRules) {
        if (r.name != name || r.rule == Rule::Marker) continue;
        if (r.drc_only && !drc) continue;
        if ((r.where == Where::RootChild && !root_child) || y < r.min_y || y > r.max_y) continue;
        if (x < r.min_x || x > r.max_x) continue;
        if (!r.not_parent.empty() && parent_name == r.not_parent) continue;
        if (r.rule == Rule::Fill) {
            const float max_x_off = (drc && r.name == "P_BG_00") ? 16.0f : 8.0f;
            const float max_y_off = (drc && r.name == "P_BgPattern_00") ? 55.0f
                                  : (drc && r.name == "P_BG_00") ? 16.0f : 8.0f;
            if (!(leaf && std::fabs(x) < max_x_off && std::fabs(y) < max_y_off && w >= 1270 && h >= 710)) continue;
        }
        if (r.rule == Rule::FillY) {
            const float min_h = r.name.starts_with("P_PauseFrame_") ? 350.0f : 695.0f;
            if (!(w >= 1190 && h >= min_h)) continue;
        }
        if (r.rule == Rule::Frame && !leaf) continue;
        if (!r.child.empty() && !has_child(r.child)) continue;
        return &r;
    }
    return nullptr;
}
inline bool is_marker(std::string_view name) {
    for (const PaneRule& r : kRules)
        if (r.rule == Rule::Marker && r.name == name) return true;
    return false;
}
// the pane's translation and scale under its rule; w, h: its scaled size
inline Transform apply(const PaneRule& r, float x, float y, float sx, float sy, float w, float h, float kx, float ky) {
    switch (r.rule) {
    case Rule::Hud: return shift(anchor_at(x, y), x, y, sx, sy, kx, ky);
    case Rule::Anchored: return shift(r.anchor, x, y, sx, sy, kx, ky);
    case Rule::Slide: return slide(r.path, x, y, sx, sy, kx, ky);
    case Rule::Fill: return {x, y, sx * cover(kx, 1280, w), sy * cover(ky, 720, h)};
    case Rule::FillY: {
        const float k = cover(ky, 720, h);
        return {x, y * k, sx, sy * k};
    }
    case Rule::Frame: return extend(r.side, x, y, sx, sy, w, h, kx, ky);
    case Rule::Offset: return {x + r.dx, y + r.dy, sx, sy};
    case Rule::Scale: {
        const float ny = (r.anchor.y != 0.0f) ? (y * ky + r.dy) : (y + r.dy);
        return {x + r.dx, ny, sx * r.scale, sy * (r.scale_y > 0.0f ? r.scale_y : r.scale)};
    }
    case Rule::Projected: return {x * kx, y * ky, sx, sy};
    case Rule::Marker: break;
    }
    return {x, y, sx, sy};
}

inline bool parked_hud(float x, float y) {
    return std::fabs(x) > 672 || std::fabs(y) > 392;
}
// Intersect the guest scissor with the centred native layout region. Call only for TV content;
// render-target aspect factors exclude resolution scaling, so this also works at 2x/3x.
inline void clip(uint32_t w, uint32_t h, float kx, float ky,
                 uint32_t& x, uint32_t& y, uint32_t& ex, uint32_t& ey) {
    if (kx == 1 && ky == 1) return;
    // Match the renderer's scissor rounding tolerance: e.g. 800/(10/9) can be just below
    // 720 in float, which must not trim an extra pixel from both edges at 16:10.
    uint32_t left = uint32_t(std::ceil((w - w / kx) * .5f - .01f));
    uint32_t top = uint32_t(std::ceil((h - h / ky) * .5f - .01f));
    x = std::max(x, left); y = std::max(y, top);
    ex = std::min(ex, w - left); ey = std::min(ey, h - top);
}
}
