#include "aspect_panes.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
using namespace aspect::panes;
static void check(bool ok) { if (!ok) { std::fprintf(stderr,"pane policy check failed\n"); std::exit(1); } }
// a pane's rule; child: the name of its one child, if any
static const PaneRule* rule(const char* name, bool rootChild, bool leaf, float x, float y, float w, float h, const char* child = nullptr) {
    return rule_for(name, rootChild, leaf, x, y, w, h, [child](std::string_view c) { return child && c == child; });
}
// where the pane goes: its rule applied, or unchanged (content)
static Transform place(const char* name, bool rootChild, bool leaf, float x, float y, float sx, float sy, float w, float h,
                       float kx, float ky, const char* child = nullptr) {
    const PaneRule* r = rule(name, rootChild, leaf, x, y, w, h, child);
    return r ? apply(*r, x, y, sx, sy, w, h, kx, ky) : Transform{x, y, sx, sy};
}
struct Pane { const char* name; float x,y,w,h; std::vector<Pane> children; };
static Transform place(const Pane& p, bool rootChild, float kx, float ky) {
    return place(p.name, rootChild, p.children.empty(), p.x, p.y, 1, 1, p.w, p.h, kx, ky);
}
int main() {
    Pane tree{"RootPane",0,0,1280,720,{
        {"P_BG_00",0,0,1280,720,{}},
        {"PF_PauseTV_00",0,0,1280,720,{}},
        {"W_Base_00",640,0,2480,700,{{"W_ItemBase_00",347,-92,478,414,{}}}},
        {"P_ItemMask_00",0,0,1290,730,{}},
        {"B_Slide_00",0,0,1280,720,{}}
    }};
    for(float a : {16.f/9,64.f/27,32.f/9,16.f/10,4.f/3}) {
        float kx=std::max(1.f,a/(16.f/9)),ky=std::max(1.f,(16.f/9)/a);
        check(place(tree,false,kx,ky).sx==1);
        for(int i=0;i<2;i++) {auto t=place(tree.children[i],true,kx,ky);check(t.sx==kx && t.sy==ky);}
        for(int i=2;i<5;i++) {auto t=place(tree.children[i],true,kx,ky);check(t.sx==1 && t.sy==1 && t.x==tree.children[i].x);}
        auto box=place(tree.children[2].children[0],false,kx,ky);check(box.x==347 && box.y==-92);
        // HUD at the edges, only as a child of the layout's root
        auto hud=place("N_TV_00",true,false,-601,338,1,1,30,40,kx,ky);check(hud.x==-601-640*(kx-1) && hud.y==338+360*(ky-1));
        auto deep=place("N_TV_00",false,false,-601,338,1,1,30,40,kx,ky);check(deep.x==-601 && deep.y==338);
        auto speak=place("L_CommandA_00",true,false,0,-247,1,1,270,114,kx,ky);check(speak.x==0 && speak.y==-247-360*(ky-1));
        // N_All_00 only for the button cluster and the place name, told apart by their children
        auto cluster=place("N_All_00",true,false,509,238,1,1,220,245,kx,ky,"P_ZR_00");
        check(cluster.x==509+640*(kx-1) && cluster.y==238+360*(ky-1));
        auto choice=place("N_All_00",true,false,0,-259,1,1,30,40,kx,ky,"N_ChoiseLR_00");check(choice.x==0 && choice.y==-259);
        // the area name (PlaceName_00): only faded in and out by its animations, always top left
        auto area=place("N_All_00",true,false,-597,291,1,1,30,40,kx,ky,"T_PlaceName_00");
        check(area.x==-597-640*(kx-1) && area.y==291+360*(ky-1));
        auto world=place("L_EnemyHP_00",true,false,200,100,1,1,205,40,kx,ky);check(world.x==200*kx && world.y==100*ky);
        // the Hero's Charm gauge: the game moves N_EnemyHP_00 inside the part
        auto gauge=place("N_EnemyHP_00",false,false,-144,103,1,1,30,40,kx,ky);check(gauge.x==-144*kx && gauge.y==103*ky);
        // The telescope's circular wipe (1716x1716) is only stretched once it no longer covers the screen.
        auto wipe=place("W_Wipe_00",false,true,0,0,66,66,1716,1716,kx,ky);
        check(wipe.sy==66 && (1280*kx<=1716 ? wipe.sx==66 : wipe.sx*26>=1280*kx-0.5f));
        // Pictograph Box frame bars reach the new screen edges and keep their inner edges.
        auto top=place("P_FramerT_00",false,true,0,360,1,1,1280,140,kx,ky);
        check(std::fabs(top.y-360*ky)<0.01f && std::fabs(top.y-140*top.sy-220)<0.01f && top.sx==kx);
        auto bottom=place("P_FrameB_00",false,true,0,-360,1,1,1280,265,kx,ky);
        check(std::fabs(bottom.y+360*ky)<0.01f && std::fabs(bottom.y+265*bottom.sy+95)<0.01f);
        auto left=place("P_FrameL_00",false,true,-640,220,1,1,360,315,kx,ky);
        check(std::fabs(left.x+640*kx)<0.01f && std::fabs(left.x+360*left.sx+280)<0.01f && left.sy==1);
        auto right=place("P_FramerR_00",false,true,640,220,1,1,360,315,kx,ky);
        check(std::fabs(right.x-640*kx)<0.01f && std::fabs(right.x-360*right.sx-280)<0.01f);
        // Stick prompts and the conducting bar move up with the top edge.
        auto stick=place("P_RStick_00",false,false,255,198,1,1,60,60,kx,ky);check(stick.x==255 && stick.y==198+360*(ky-1));
        // Auction bid box: with the message window above it, in the top-left corner at the other end.
        auto talk=place("N_AuctionRupy_00",false,false,-321,-56,1,1,30,40,kx,ky);
        auto corner=place("N_AuctionRupy_00",false,false,-551,295,1,1,30,40,kx,ky);
        check(talk.x==-321 && std::fabs(talk.y-(-56-360*(ky-1)))<0.01f);
        check(std::fabs(corner.x-(-551-640*(kx-1)))<0.01f && std::fabs(corner.y-(295+360*(ky-1)))<0.01f);
        auto meter=place("N_Meter_00",false,false,-7,-280,1,1,30,40,kx,ky);check(meter.x==-7 && meter.y==-280-360*(ky-1));
        // Exact native scissor on integral-size targets, including tall pictures and 2x resolution.
        for (uint32_t scale : {1u,2u,3u}) {
            uint32_t w=uint32_t(std::lround(1280*scale*kx)),h=uint32_t(std::lround(720*scale*ky));
            uint32_t x=0,y=0,ex=w,ey=h;clip(w,h,kx,ky,x,y,ex,ey);
            check(ex-x<=1280*scale && ey-y<=720*scale && ex-x>=1280*scale-1 && ey-y>=720*scale-1);
            if (a != 64.f/27) check(ex-x==1280*scale && ey-y==720*scale);
            uint32_t ox=x,oy=y;clip(w,h,kx,ky,x,y,ex,ey);check(x==ox&&y==oy);
        }
    }
    check(parked_hud(700,0) && parked_hud(0,400) && !parked_hud(640,360));
    check(!is_marker("W_Cursor_00") && !is_marker("N_FloorCenter_00") && is_marker("N_EnemyHP_00"));
    check(!rule("T_CommandA_00",false,false,0,0,30,40) && is_marker("T_CommandA_00"));  // a marker is not moved itself
    // backgrounds only as a leaf at the centre covering the screen; frame bars only as a leaf
    check(!rule("P_BG_00",true,false,0,0,1280,720) && !rule("P_BG_00",true,true,1280,0,1280,720) && !rule("P_BG_00",true,true,0,0,300,200));
    check(rule("P_FrameB_00",false,true,0,-360,1280,265) && !rule("P_FrameB_00",false,false,0,-360,1280,265));
    // the message window's own N_BatonSign_00 (a song's notes) stays
    check(rule("N_BatonSign_00",false,false,0,245,30,40) && !rule("N_BatonSign_00",false,false,0,-26,562,58));
    // the wind arrow's name is shared: the map screen's (y 0) moves on DRC, the in-game overlay's
    // (y -169) stays with its touch area, and TV is untouched.
    constexpr float kTallKy = 48.0f / 31.0f;
    auto drcRule = [](const char* name, bool rootChild, bool leaf, float x, float y, float w, float h,
                      bool drc, const char* parent = "") {
        return rule_for(name, rootChild, leaf, x, y, w, h, [](std::string_view) { return false; }, drc, parent);
    };
    auto drcPlace = [&](const char* name, bool rootChild, bool leaf, float x, float y, float sx, float sy,
                        float w, float h, float kx, float ky, bool drc, const char* parent = "") {
        const PaneRule* r = drcRule(name, rootChild, leaf, x, y, w, h, drc, parent);
        return r ? apply(*r, x, y, sx, sy, w, h, kx, ky) : Transform{x, y, sx, sy};
    };
    // Menu frames (FillY): MenuMap_00, MenuItem_00, MenuMiiverse_00, DungeonMap_00 (no double-stretch), WarpMap_00 excluded.
    auto mapFrame = drcPlace("W_Base_00", false, false, 0, 0, 1, 1, 1200, 700, 1, kTallKy, true, "N_All_00");
    check(std::fabs(mapFrame.sy - kTallKy) < 0.001f && mapFrame.sx == 1 && mapFrame.y == 0);
    auto itemFrame = drcPlace("W_Base_00", false, false, 640, 0, 1, 1, 2480, 700, 1, kTallKy, true, "N_All_00");
    check(std::fabs(itemFrame.sy - kTallKy) < 0.001f && itemFrame.x == 640);
    auto miiFrame = drcPlace("W_Base_00", false, false, 0, 350, 1, 1, 1200, 700, 1, kTallKy, true, "N_All_00");
    check(std::fabs(miiFrame.sy - kTallKy) < 0.001f && std::fabs(miiFrame.y - 350 * kTallKy) < 0.01f);
    check(drcRule("W_BaseEdgeShadow_00", false, false, 0, 0, 1198, 700, true, "N_All_00") != nullptr);
    check(drcRule("W_Base_00", false, false, 0, 0, 1200, 700, true, "W_BaseEdgeShadow_00") == nullptr);
    check(drcRule("W_BaseGlowLine_00", false, false, 0, 0, 1200, 700, true, "W_BaseEdgeShadow_00") == nullptr);
    check(drcRule("W_Base_00", false, false, 72, -30, 695, 640, true, "N_All_00") == nullptr);  // WarpMap_00
    check(drcRule("W_Base_00", false, false, 0, 0, 1200, 700, false, "N_All_00") == nullptr);   // TV untouched
    // MenuItem_00 dim masks: DRC only.
    check(drcRule("P_ItemMask_00", false, true, 0, 0, 1290, 730, true) != nullptr);
    check(drcRule("P_BagItemMask_00", false, true, 0, 0, 1290, 730, true) != nullptr);
    check(drcRule("P_ItemMask_00", false, true, 0, 0, 1290, 730, false) == nullptr);
    check(drcRule("P_BagItemMask_00", false, true, 0, 0, 1290, 730, false) == nullptr);
    // BatonSignList_00 P_BgPattern_00 (y=49) fills on DRC only.
    check(drcRule("P_BgPattern_00", false, true, -1, 49, 1280, 720, true) != nullptr);
    check(drcRule("P_BgPattern_00", false, true, -1, 49, 1280, 720, false) == nullptr);
    // Sea chart grid: MenuMap_00 (0,0) scales on DRC, WarpMap_00 (-2,14) and TV stay put.
    auto seaGrid = drcPlace("L_Map_00", false, false, 0, 0, 1, 1, 2511, 752, 1, kTallKy, true);
    check(std::fabs(seaGrid.sx - 1.30f) < 0.001f && std::fabs(seaGrid.sy - 1.30f) < 0.001f);
    check(drcRule("L_Map_00", false, false, -2, 14, 2511, 752, true) == nullptr);
    check(drcRule("L_Map_00", false, false, 0, 0, 2511, 752, false) == nullptr);
    // Place-name banner: MenuMap_00 (-382,192) moves on DRC, WarpMap_00 (-196,264) and TV stay put.
    auto mapArea = drcPlace("W_AreaNameBase_00", false, false, -382, 192, 1, 1, 358, 88, 1, kTallKy, true);
    check(mapArea.y < 192);
    check(drcRule("W_AreaNameBase_00", false, false, -196, 264, 358, 88, true) == nullptr);
    check(drcRule("W_AreaNameBase_00", false, false, -382, 192, 358, 88, false) == nullptr);
    // Stele moves, its Triforce children inherit without a rule (no double-shift); P_FontHairal_01 stays put.
    check(drcRule("P_MapDeco_00", false, false, 0, 0, 190, 125, true) != nullptr);
    check(drcRule("P_DecoTriforce_00", false, true, -3, -5, 6, 6, true, "P_MapDeco_00") == nullptr);
    check(drcRule("P_DecoTriforce_01", false, true, 0, -11, 6, 6, true, "P_MapDeco_00") == nullptr);
    check(drcRule("P_DecoTriforce_02", false, true, -6, -11, 6, 6, true, "P_MapDeco_00") == nullptr);
    check(drcRule("P_FontHairal_01", false, true, -975, -249, 288, 80, true) == nullptr);
    // N_TreMap_00: MenuMap_00 (-830,-99) moves, TreMap_00's child N_TreMap_00 (0,0) does not double-shift.
    check(drcRule("N_TreMap_00", false, false, -830, -99, 30, 40, true) != nullptr);
    check(drcRule("N_TreMap_00", false, false, 0, 0, 200, 200, true) == nullptr);
    // L_BtnFishMan_00: MenuMap_00 (0,143) moves, island balloon's (-33,34) stays put.
    check(drcRule("L_BtnFishMan_00", false, false, 0, 143, 92, 110, true) != nullptr);
    check(drcRule("L_BtnFishMan_00", false, false, -33, 34, 92, 110, true) == nullptr);
    // Wind arrow: map moves on DRC, overlay stays at -169, TV stays at 0.
    auto mapArrow = drcPlace("N_WindNow_00", false, false, 0, 0, 1, 1, 30, 40, 1, kTallKy, true);
    auto overlayArrow = drcPlace("N_WindNow_00", false, false, 446, -169, 1, 1, 30, 40, 1, kTallKy, true);
    auto tvArrow = drcPlace("N_WindNow_00", false, false, 0, 0, 1, 1, 30, 40, 1, 1, false);
    check(mapArrow.y == 511 && mapArrow.x == -93 && overlayArrow.y == -169 && overlayArrow.x == 446 && tvArrow.y == 0);
    // Decorative Hylian glyphs follow stele (15..29) and compass (00..12); Map_00's 13/14/30 untouched.
    check(drcRule("P_DecoFont_00", false, true, -100, -337, 50, 10, true) != nullptr);
    check(drcRule("P_DecoFont_19", false, true, -58, -31, 115, 38, true) != nullptr);
    check(drcRule("P_DecoFont_13", false, true, 0, 0, 50, 10, true) == nullptr);
    check(drcRule("P_DecoFont_14", false, true, 0, 0, 50, 10, true) == nullptr);
    check(drcRule("P_DecoFont_30", false, true, 0, 0, 50, 10, true) == nullptr);
    // Menu tabs move up with Vert+ on DRC only.
    auto tab0 = drcPlace("N_MenuBtn_00", false, false, -462, 330, 1, 1, 30, 240, 1, kTallKy, true);
    auto tab0Tv = drcPlace("N_MenuBtn_00", false, false, -462, 330, 1, 1, 30, 240, 1, kTallKy, false);
    check(tab0.y > 470 && tab0.y < 500 && tab0Tv.y == 330);
    // DungeonMap_00: map area scales 1.24x with clean right margin, centred name banner at top, large 1.08x floor buttons + items on left; TV untouched.
    auto dMap = drcPlace("N_MapArea_00", false, false, 224, -26, 1, 1, 500, 500, 1, kTallKy, true, "N_All_00");
    check(std::fabs(dMap.sx - 1.24f) < 0.001f && std::fabs(dMap.sy - 1.24f) < 0.001f &&
          std::fabs(dMap.x - 146.0f) < 0.1f && std::fabs(dMap.y - (-98.0f)) < 0.1f);
    check(drcRule("N_MapArea_00", false, false, 224, -26, 500, 500, false, "N_All_00") == nullptr);
    auto dFloorBase = drcPlace("W_FloorBase_00", false, false, 0, 10, 1, 1, 430, 380, 1, kTallKy, true, "N_Floor_00");
    auto dFloor = drcPlace("W_Floor_00", false, false, 0, -365, 1, 1, 190, 364, 1, kTallKy, true, "N_FloorNoData_00");
    check(std::fabs(dFloorBase.sx - 0.68f) < 0.001f && std::fabs(dFloorBase.sy - 1.08f) < 0.001f &&
          std::fabs(dFloor.sx - 1.08f) < 0.001f && std::fabs(dFloor.sy - 1.08f) < 0.001f &&
          std::fabs(dFloorBase.x - dFloor.x) < 0.01f);
    // MenuItem_00 Page 1 (ITEMS): Y/X/R bar, chevron grid, 1x4 bottles row, side-by-side Save/Options + collision guards.
    auto slideBar = drcPlace("L_IconSlideArea_00", false, false, 249, 190, 1, 1, 964, 139, 1, kTallKy, true, "N_All_01");
    check(std::fabs(slideBar.sx - 1.28f) < 0.001f && std::fabs(slideBar.y - 349.0f) < 0.1f);
    check(drcRule("L_IconSlideArea_00", false, false, 249, 190, 964, 139, true, "N_ScreenSize_00") == nullptr);
    check(drcRule("L_BtnItemIcon_00", false, false, -208, -98, 140, 140, true, "N_ScreenSize_00") == nullptr);
    check(drcRule("L_BtnItemIcon_00", false, false, -154, 38, 140, 140, true, "N_All_00") != nullptr);
    check(drcRule("L_BtnItemIcon_00", false, false, -154, 38, 140, 140, false, "N_All_00") == nullptr);
    // 4 Bottles form a symmetric full-width 1x4 horizontal row at y=-300.
    auto bot0 = drcPlace("L_BtnItemIcon_05", false, false, -481, -98, 1, 1, 140, 140, 1, kTallKy, true, "N_All_00");
    auto bot1 = drcPlace("L_BtnItemIcon_06", false, false, -353, -98, 1, 1, 140, 140, 1, kTallKy, true, "N_All_00");
    auto bot2 = drcPlace("L_BtnItemIcon_12", false, false, -443, -234, 1, 1, 140, 140, 1, kTallKy, true, "N_All_00");
    auto bot3 = drcPlace("L_BtnItemIcon_13", false, false, -315, -234, 1, 1, 140, 140, 1, kTallKy, true, "N_All_00");
    check(std::fabs(bot0.y - (-300.0f)) < 0.1f && std::fabs(bot1.y - bot0.y) < 0.01f &&
          std::fabs(bot2.y - bot0.y) < 0.01f && std::fabs(bot3.y - bot0.y) < 0.01f);
    check(std::fabs(bot0.x + bot3.x) < 0.1f && std::fabs(bot1.x + bot2.x) < 0.1f &&
          std::fabs(bot0.sx - 1.28f) < 0.001f);
    // Active bag icon L_BtnItemIconFront_00 aligns with each of the 3 bag slots.
    auto bag0 = drcPlace("L_BtnItemIcon_01", false, false, 54, 38, 1, 1, 140, 140, 1, kTallKy, true, "N_All_00");
    auto bag0Front = drcPlace("L_BtnItemIconFront_00", false, false, 54, 38, 1, 1, 140, 140, 1, kTallKy, true, "N_All_01");
    auto bag1 = drcPlace("L_BtnItemIcon_08", false, false, -8, -98, 1, 1, 140, 140, 1, kTallKy, true, "N_All_00");
    auto bag1Front = drcPlace("L_BtnItemIconFront_00", false, false, -8, -98, 1, 1, 140, 140, 1, kTallKy, true, "N_All_01");
    auto bag2 = drcPlace("L_BtnItemIcon_15", false, false, 50, -234, 1, 1, 140, 140, 1, kTallKy, true, "N_All_00");
    auto bag2Front = drcPlace("L_BtnItemIconFront_00", false, false, 50, -234, 1, 1, 140, 140, 1, kTallKy, true, "N_All_01");
    check(std::fabs(bag0.x - bag0Front.x) < 0.01f && std::fabs(bag0.y - bag0Front.y) < 0.01f);
    check(std::fabs(bag1.x - bag1Front.x) < 0.01f && std::fabs(bag1.y - bag1Front.y) < 0.01f);
    check(std::fabs(bag2.x - bag2Front.x) < 0.01f && std::fabs(bag2.y - bag2Front.y) < 0.01f);
    // W_InFrame_00 + Save/Options form a centred horizontal bottom bar in MenuItem_00, never in SequenceOption_00 / SequenceWindow_00.
    auto itemInFrame = drcPlace("W_InFrame_00", false, false, -399, 110, 1, 1, 310, 226, 1, kTallKy, true, "N_All_00");
    auto itemSave = drcPlace("L_MenuSave_00", false, false, -397, 156, 1, 1, 262, 90, 1, kTallKy, true, "N_All_00");
    auto itemOpt = drcPlace("L_MenuOption_00", false, false, -397, 64, 1, 1, 262, 90, 1, kTallKy, true, "N_All_00");
    check(std::fabs(itemInFrame.x) < 0.1f && std::fabs(itemInFrame.y - (-441.0f)) < 0.1f);
    check(std::fabs(itemSave.y - itemOpt.y) < 0.1f && std::fabs(itemSave.x + itemOpt.x) < 0.1f &&
          std::fabs(itemSave.sx - 1.30f) < 0.001f);
    check(drcRule("W_InFrame_00", false, false, 99, -271, 910, 174, true, "N_All_01") == nullptr);
    check(drcRule("W_InFrame_00", false, false, 0, 56, 816, 267, true, "N_All_01") == nullptr);
    // MenuItem_00 Page 2 (COLLECTION): Triforce centrepiece centred at local x=1280 (screen 0), boxes scaled.
    auto triforceBox = drcPlace("W_CollectBase_01", false, false, 1108, -192, 1, 1, 528, 181, 1, kTallKy, true, "N_All_00");
    auto triforce = drcPlace("L_Collection_00", false, false, 1372, -200, 1, 1, 1484, 1124, 1, kTallKy, true, "N_All_00");
    check(std::fabs(triforceBox.sx - 1.45f) < 0.001f && std::fabs(triforceBox.x + 528 * 1.45f * 0.5f - 1280.0f) < 0.1f);
    check(std::fabs(triforce.sx - 1.45f) < 0.001f && std::fabs(triforce.x - 1280.0f) < 0.1f);
    // SaveData_00 (File Details) also has L_Collection_00 at (-250,-180): must NOT match MenuItem_00.
    check(drcRule("L_Collection_00", false, false, -250, -180, 1484, 1124, true, "P_StatusBase_00") == nullptr);
    // Standalone dragged item icon (RootPane -> N_ItemIcon_00) is marked non-content on DRC only.
    check(drcRule("N_ItemIcon_00", true, false, 0, 0, 45, 45, true, "RootPane") != nullptr);
    check(drcRule("N_ItemIcon_00", false, false, 0, 0, 45, 45, true, "L_BtnItemIcon_00") == nullptr);
    check(drcRule("N_ItemIcon_00", true, false, 0, 0, 45, 45, false, "RootPane") == nullptr);
    // PictographList_00 guards: N_NoData_00 (0,62) moves, MenuMap/DungeonMap (0,0) stays; N_Nnumber_00 (0,-150) moves, PictographBox (250,-178) stays.
    check(drcRule("N_NoData_00", false, false, 0, 62, 30, 40, true, "N_All_00") != nullptr);
    check(drcRule("N_NoData_00", false, false, 0, 0, 30, 40, true, "N_All_00") == nullptr);
    check(drcRule("N_Nnumber_00", false, false, 0, -150, 30, 40, true, "N_All_00") != nullptr);
    check(drcRule("N_Nnumber_00", false, false, 250, -178, 30, 40, true, "N_All_00") == nullptr);
    // StartSequeneBG_00 (File Select parchment + header): DRC-only, BtnSaveData_00 P_BaseSh_00 excluded by size.
    check(drcRule("P_BaseSh_00", false, true, 10, -10, 1280, 720, true, "N_All_00") != nullptr);
    check(drcRule("P_BaseSh_00", false, true, 7, -4, 1010, 150, true, "RootPane") == nullptr);
    auto fsHdr = drcPlace("N_Header_00", false, false, 0, 282, 1, 1, 30, 40, 1, kTallKy, true, "N_All_00");
    check(fsHdr.y > 420 && fsHdr.y < 450 && drcRule("N_Header_00", false, false, 0, 282, 30, 40, false, "N_All_00") == nullptr);
    // SequenceOption_00, SequenceWindow_00, WarpMap_00, InformationDRC_00: DRC-only and collision-safe.
    auto opt = drcPlace("N_All_01", false, false, -60, 0, 1, 1, 35, 40, 1, kTallKy, true, "N_All_00");
    check(std::fabs(opt.sx - 1.12f) < 0.001f && drcRule("N_All_01", false, false, 0, 0, 40, 800, true, "RootPane") == nullptr);
    check(rule_for("N_All_01", false, false, 0, 0, 30, 40, [](std::string_view c) { return c == "N_BaseArea_00"; }, true, "N_All_00") != nullptr);
    check(rule_for("N_All_01", false, false, 0, 0, 30, 40, [](std::string_view c) { return c == "N_BaseArea_00"; }, false, "N_All_00") == nullptr);
    auto warp = drcPlace("N_All_00", true, false, -72, 0, 1, 1, 40, 40, 1, kTallKy, true, "RootPane");
    check(std::fabs(warp.sx - 1.30f) < 0.001f && drcRule("N_All_00", true, false, 0, 0, 40, 40, true, "RootPane") == nullptr);
    const PaneRule* infoRule = rule_for("N_All_00", true, false, 0, 0, 40, 40, [](std::string_view c) { return c == "W__InfoDRC_00"; }, true, "RootPane");
    check(infoRule != nullptr);
    check(rule_for("N_All_00", true, false, 0, 0, 40, 40, [](std::string_view c) { return c == "W__InfoDRC_00"; }, false, "RootPane") == nullptr);
    // InformationDRC_00: centred at y=0, and slides completely off the 31:27 top (+557.4) at OutAll y=500.
    auto infoShown = apply(*infoRule, 0, 0, 1, 1, 40, 40, 1, kTallKy);
    auto infoOut = apply(*infoRule, 0, 500, 1, 1, 40, 40, 1, kTallKy);
    check(std::fabs(infoShown.y) < 0.01f && std::fabs(infoShown.sx - 1.25f) < 0.001f);
    check(infoOut.y - 266.0f * infoOut.sy * 0.5f > 360.0f * kTallKy + 20.0f);
    // Pause_00 top/bottom vignette bars stretch seamlessly around Y=0 on DRC (never TV).
    auto pfTop = drcPlace("P_PauseFrame_00", false, true, 0, 185, 1, 1, 1300, 370, 1, kTallKy, true, "N_DRC_00");
    auto pfBot = drcPlace("P_PauseFrame_01", false, true, 0, -185, 1, 1, 1300, 370, 1, kTallKy, true, "N_DRC_00");
    check(std::fabs(pfTop.y - 185.0f * kTallKy) < 0.2f && std::fabs(pfTop.sy - kTallKy) < 0.001f);
    check(std::fabs(pfBot.y + 185.0f * kTallKy) < 0.2f && std::fabs(pfBot.sy - kTallKy) < 0.001f);
    check(drcRule("P_PauseFrame_00", false, true, 0, 185, 1300, 370, false, "N_DRC_00") == nullptr);
    // Special sea charts (Triforce_00 x=12, TincleTower_00 y=-14): P_BG_00 stretches on DRC.
    check(drcRule("P_BG_00", false, true, 12, 0, 1290, 730, true, "N_All_01") != nullptr);
    check(drcRule("P_BG_00", false, true, 0, -14, 1290, 730, true, "N_All_01") != nullptr);
    check(!rule("N_All_00",true,false,0,0,30,40));
    uint32_t x=0,y=0,ex=1280,ey=720;clip(1280,720,1,1,x,y,ex,ey);check(x==0&&y==0&&ex==1280&&ey==720);
    std::puts("pane rules: five aspects, filters, frame trees, cursor alignment, HUD and clipping passed");
}
