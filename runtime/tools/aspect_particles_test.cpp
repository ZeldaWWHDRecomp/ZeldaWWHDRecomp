#include "aspect.h"
#include "gfx/tall_gamepad.h"
#include "savestate.h"
#include "runtime.h"
#include "gx2/gx2_cmd.h"
#include "mods/hud_layout_parts.h"
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstring>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif

void log_msg(const char*, ...) {}
namespace mem { uint32_t host_alloc(uint32_t, uint32_t) { return 0; } }
static std::atomic<int> block_begins{0}, block_ends{0};
static std::atomic<bool> pause_draw{false}, draw_entered{false}, release_draw{false};
namespace threads {
void block_begin() { block_begins.fetch_add(1, std::memory_order_release); }
void block_end() { block_ends.fetch_add(1, std::memory_order_release); }
}
namespace framegen { bool requested() { return false; } }  // 60 fps (generated): off in this test
namespace hud_layout { bool marked() { return false; } }  // (no layout marker in this test)
namespace gx2 {
void emit(Op, const uint32_t*, uint32_t) {}
bool recording_display_list() { return false; }
}
namespace mods::cemu { float aspect_ratio() { return 0; } }
namespace mods { void play_context_pane(uint32_t) {} }  // the context buttons' pane observer (mods/play_context.cpp)
namespace mods { bool play_context_logs_panes() { return false; } }
static uint32_t faded_pane = 0;
static float hud_alpha = 1.f;
namespace mods { float hud_fade_alpha_of(uint32_t p) { return p == faded_pane ? hud_alpha : 1.f; } int hud_pane_hide(uint32_t) { return 0; } }  // HUD fades (mods/hud_fade.cpp)
// the player's own HUD layout (mods/hud_fade.cpp): `pane` is the rupee counter once a part was changed
static bool parts_used = false, off_tv = false;
static mods::hudparts::Place own_place;
static uint32_t target_regs[0xB000];
namespace gx2 { uint32_t* regs() { return target_regs; } }
namespace mods::coop { void particle(Cpu*) {} namespace sync { bool hud_hidden() { return false; } } }  // online co-op (mods/coop_*.cpp)
namespace button_glyphs { void calculate_pane(Cpu* c,PpcFunc fn) { fn(c); } void draw_pane(Cpu* c,PpcFunc fn) { fn(c); } }
static constexpr uint32_t base=0x20000000, pane=base+0x100, out=base+0x200,
    root=base+0xa00, emitter=base+0x400, projection=base+0x900;
static float drawn[16];
static unsigned draws = 0, hud_draws = 0;
static uint8_t drawn_alpha = 0, calculated_alpha = 0;
namespace mods {
hudparts::Place hud_part_place(int) { return own_place; }
bool hud_parts_used() { return parts_used; }
int hud_part_of(uint32_t p) { return parts_used && p == pane ? hudparts::kRupees : -1; }
bool one_screen_off_tv() { return off_tv; }
}
extern "C" void hook_028766CC(Cpu*);
extern "C" void hook_02877100(Cpu*);
extern "C" {
void f_02874038_orig(Cpu*) {}
void f_028766CC_orig(Cpu* c) {
    if(c->r[3]==root) {
        c->r[3]=pane;hook_028766CC(c);c->r[3]=root;
    } else {
        // nw4f recomputes a pane's matrix only when the pane or its parent changed; otherwise the
        // cached one stays. A stale cache is what a lost dirty bit after a HUD mode change leaves.
        if(!c->r[5] && !(ld8(pane+0x44)&0x10)) return;
        st8(pane+0x44,uint8_t(ld8(pane+0x44)&~0x10));
        stf32(pane+0x54,ldf32(pane+0x1c));stf32(pane+0x64,ldf32(pane+0x20));
        stf32(pane+0x48,ldf32(pane+0x34));stf32(pane+0x5c,ldf32(pane+0x38));calculated_alpha=ld8(pane+0x45);
    }
}
void f_02877100_orig(Cpu*) {
    ++hud_draws;
    if (pause_draw.exchange(false, std::memory_order_acq_rel)) {
        draw_entered.store(true, std::memory_order_release);
        while (!release_draw.load(std::memory_order_acquire)) std::this_thread::yield();
    }
}
void f_028F8250_orig(Cpu*) {}
void f_02001924_orig(Cpu*) {}
void f_0265C790_orig(Cpu*) {}
void f_0267FFDC_orig(Cpu*) {}
void f_026BC634_orig(Cpu*) {}
void f_025A847C_orig(Cpu* c) { c->r[3]=emitter; }
void f_02704D2C_orig(Cpu* c) {
    stf32(c->r[3],ldf32(c->r[4]+0x54));
    stf32(c->r[3]+4,ldf32(c->r[4]+0x64));
    stf32(c->r[3]+8,0);
}
void f_0282D9C0_orig(Cpu* c) {
    ++draws; drawn_alpha = ld8(emitter+0x247);
    for(unsigned i=0;i<16;++i) drawn[i]=ldf32(c->r[5]+4*i);
}
void hook_025A847C(Cpu*);
void hook_02704D2C(Cpu*);
void hook_0282D9C0(Cpu*);
}
static void mode(int m) { aspect::set_mode(m);aspect::on_swap(); }
static void frames(int n) { for(int i=0;i<n;++i) aspect::on_swap(); }
static void pane_at(float x,float y) {
    if(ldf32(pane+0x1c)!=x || ldf32(pane+0x20)!=y) {  // the game's setter marks what it changed
        stf32(pane+0x1c,x);stf32(pane+0x20,y);
        st8(pane+0x44,uint8_t(ld8(pane+0x44)|0x10));
    }
    Cpu c{};c.r[3]=root;hook_028766CC(&c);
}
static bool hud_pane_drawn() {
    Cpu c{};c.r[3]=pane;hud_draws=0;hook_02877100(&c);
    return hud_draws==1;
}
static void capture() {
    Cpu c{};c.r[3]=out;c.r[4]=pane;hook_02704D2C(&c);
    stf32(emitter+0x22c,ldf32(out));stf32(emitter+0x230,-ldf32(out+4));
    c.r[4]=7;c.r[6]=out;hook_025A847C(&c);
}
static void draw(unsigned group) {
    st8(emitter+0x262,group);
    uint32_t before[16];for(unsigned i=0;i<16;++i)before[i]=ld32(projection+4*i);
    const uint32_t x=ld32(emitter+0x22c),y=ld32(emitter+0x230);
    const uint8_t alpha = ld8(emitter+0x247);
    Cpu c{};c.r[3]=emitter+0x9c;c.r[5]=projection;hook_0282D9C0(&c);
    for(unsigned i=0;i<16;++i)assert(before[i]==ld32(projection+4*i));
    assert(x==ld32(emitter+0x22c)&&y==ld32(emitter+0x230));
    assert(alpha == ld8(emitter+0x247));
}
static bool close(float a,float b) { return std::abs(a-b)<0.00001f; }
static bool about(float a,float b) { return std::abs(a-b)<0.01f; }
// #937: the player's own place for a part, on top of the anchoring
static void own_layout() {
    std::strcpy((char*)mem::ptr(pane+0x80),"L_Rupy_00");
    st8(pane+0x45,200);st8(emitter+0x247,200);faded_pane=0;
    const auto target=[](uint32_t w,uint32_t h) { target_regs[0xA030]=w;target_regs[0xA038]=h; };
    // calculates with the game's own place, and checks that the game's values are left as they were
    const auto at=[](float x,float y) {
        pane_at(x,y);
        assert(ldf32(pane+0x1c)==x&&ldf32(pane+0x20)==y&&ldf32(pane+0x34)==1&&ldf32(pane+0x38)==1&&ld8(pane+0x45)==200);
    };
    target(1280,720);
    mode(aspect::kOriginal);frames(4);at(525,-319);capture();draw(7);
    assert(ldf32(pane+0x54)==525&&ldf32(pane+0x64)==-319&&drawn[3]==0);
    // moved: the matrix has it, and the sparkle bound before follows
    parts_used=true;own_place={-500,-250,100,false};at(525,-319);
    assert(about(ldf32(pane+0x54),525-640)&&about(ldf32(pane+0x64),-319+180)&&hud_pane_drawn());
    draw(7);assert(close(drawn[3],-1)&&close(drawn[7],.5f));
    // the same at 21:9: anchored to the right edge, then half of the wider HUD to the left
    const float kx=(64.f/27)/(16.f/9);
    mode(aspect::k21x9);at(525,-319);
    assert(about(ldf32(pane+0x54),525+640*(kx-1)-640*kx)&&hud_pane_drawn());
    // resized: from its corner, and the sparkle with it, its emitter on the pane
    mode(aspect::kOriginal);own_place={0,0,200,false};at(525,-319);
    assert(ldf32(pane+0x48)==2&&about(ldf32(pane+0x54)+2*128,525+128)&&about(ldf32(pane+0x64)-2*27,-319-27));
    draw(7);assert(close(drawn[0],2.f/640)&&close(drawn[5],-2.f/360));
    assert(std::abs(drawn[0]*float(ldf32(emitter+0x22c))+drawn[3]-float(ldf32(pane+0x54))/640)<.0001f);
    // the game slides it off the screen: a moved part fades instead of showing where it waits
    own_place={0,-500,100,false};
    at(525,-362);assert(calculated_alpha==100&&hud_pane_drawn());
    at(525,-466);assert(!hud_pane_drawn());
    unsigned before=draws;draw(7);assert(draws==before);
    // always hidden, with its sparkles
    own_place={0,0,100,true};at(525,-319);
    assert(!hud_pane_drawn());before=draws;draw(7);assert(draws==before);
    // a layout on the GamePad keeps the game's own look, except in Off-TV Play; at 16:9 the target's size tells
    frames(8);target(854,480);aspect::layout_root_target(root,true);
    at(525,-319);assert(hud_pane_drawn()&&calculated_alpha==200);
    off_tv=true;at(525,-319);assert(!hud_pane_drawn());off_tv=false;
    target(1280,720);aspect::layout_root_target(root,false);at(525,-319);assert(!hud_pane_drawn());
    // reset: the game's own look again, without the game marking the pane
    own_place={};at(525,-319);draw(7);
    assert(ldf32(pane+0x54)==525&&ldf32(pane+0x64)==-319&&ldf32(pane+0x48)==1&&hud_pane_drawn());
    assert(drawn[3]==0&&drawn[0]==float(ldf32(projection))&&drawn_alpha==200);
    parts_used=false;
}
int main() {
    void* address=mem::ptr(base);
#ifdef _WIN32
    assert(VirtualAlloc(address,0x10000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE)==address);
#else
    assert(mmap(address,0x10000,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0)==address);
#endif
    std::strcpy((char*)mem::ptr(pane+0x80),"L_Arrow_00");
    stf32(root+0x48,1);stf32(root+0x5c,1);
    st32(pane+0x0c,root);st32(pane+0x14,pane+0x14);
    stf32(pane+0x34,1);stf32(pane+0x38,1);stf32(pane+0x3c,16);stf32(pane+0x40,16);
    stf32(projection,1.f/640);stf32(projection+20,-1.f/360);
    stf32(projection+40,-1);stf32(projection+60,1);
    mode(aspect::kOriginal);pane_at(390,280);capture();draw(7);
    assert(close(drawn[0],1.f/640)&&drawn[3]==0&&drawn[7]==0);
    for(unsigned i=0;i<16;++i) {
        uint32_t bits;std::memcpy(&bits,&drawn[i],4);assert(bits==ld32(projection+4*i));
    }
    // Authored animation is not an aspect offset, and must stay unchanged.
    pane_at(430,280);draw(7);assert(drawn[3]==0&&drawn[7]==0);
    pane_at(390,280);
    // An emitter created at 16:9 follows the same pane after widening.
    const float kx=(64.f/27)/(16.f/9), dx=640*(kx-1);
    mode(aspect::k21x9);pane_at(390,280);draw(7);
    assert(close(drawn[0],1.f/(640*kx))&&close(drawn[3],dx/(640*kx)));
    // A later pane query at the same coordinates cannot rebind a live emitter.
    const uint32_t other=base+0xc00;
    st32(other+0x0c,pane);st32(other+0x14,other+0x14);
    std::strcpy((char*)mem::ptr(other+0x80),"other_effect");
    stf32(other+0x54,390);stf32(other+0x64,280);
    Cpu duplicate{};duplicate.r[3]=out;duplicate.r[4]=other;hook_02704D2C(&duplicate);
    draw(7);assert(close(drawn[3],dx/(640*kx)));
    // The reverse switch must also undo the position captured at creation.
    capture();mode(aspect::kOriginal);pane_at(390,280);draw(7);
    assert(close(drawn[0],1.f/640)&&close(drawn[3],-dx/640));
    // Vert+ keeps effects round and follows the upper/lower pane anchors.
    mode(aspect::k16x10);const float ky=(16.f/9)/(16.f/10),dy=360*(ky-1);
    pane_at(390,280);draw(8);
    assert(close(drawn[5],-1.f/(360*ky))&&close(drawn[7],dy/(360*ky)));
    // All TV 2D groups share projection scaling; world and GamePad groups do not.
    for(unsigned group:{0u,4u,6u,11u,12u}) {
        draw(group);assert(close(drawn[0],1.f/640)&&close(drawn[5],-1.f/360));
        assert(drawn[3]==0&&drawn[7]==0);
    }
    for(unsigned group:{7u,8u,9u,10u}) {draw(group);assert(close(drawn[5],-1.f/(360*ky)));}
    // The association survives a full-state load in a fresh host history.
    ss::Writer state;aspect::ss_save_particles(state);
    ss::Reader saved(state.b.data(),state.b.size());
    assert(aspect::ss_validate_particles(saved));
    for(size_t n=1;n<state.b.size();++n)
        assert(!aspect::ss_validate_particles(ss::Reader(state.b.data(),n)));
    aspect::ss_load_particles(ss::Reader());draw(7);assert(drawn[3]==0&&drawn[7]==0);
    aspect::ss_load_particles(saved);aspect::ss_reset();pane_at(390,280);draw(7);
    assert(close(drawn[7],dy/(360*ky)));
    // Wider and window-derived custom ratios use the same projection path.
    for(int m:{aspect::k32x9,aspect::kWindow}) {
        if(m==aspect::kWindow)aspect::set_window_aspect(2.1f);
        mode(m);pane_at(390,280);draw(7);
        const float wide=aspect::game()/(16.f/9);
        assert(close(drawn[0],1.f/(640*wide)));
    }
    // The 4:3 preset uses the same Vert+ projection and keeps HUD particles round and anchored.
    mode(aspect::k4x3);pane_at(390,280);draw(7);
    const float tall=(16.f/9)/(4.f/3);
    assert(close(drawn[5],-1.f/(360*tall)) && close(drawn[7],(tall-1)/tall));
    mode(aspect::k16x10);pane_at(390,280);
    // The HUD constraint keeps the pane (and its particles) inside the chosen shape while the picture
    // projection still widens: captured at 16:9, then matched, the pane moves by the picture's half
    // extra; constrained it stays where it was.
    aspect::set_hud_mode(aspect::kHud16x9);
    mode(aspect::k32x9);pane_at(390,280);capture();draw(7);
    assert(close(drawn[0],1.f/(640*2)) && close(drawn[3],0));
    aspect::set_hud_mode(aspect::kHudMatch);pane_at(390,280);draw(7);
    assert(close(drawn[0],1.f/(640*2)) && close(drawn[3],640.f/(640*2)));
    // Constraining back to a narrower HUD shape while the picture stays wide must recompute the panes
    // whose offset goes away: their cached matrix still sits at the picture's edge, and the draw hook
    // takes it for a pane the game parked off the screen (the hearts and magic bar disappeared so).
    frames(4);  // past the 4-swap recompute window of the aspect change above
    aspect::set_hud_mode(aspect::kHud16x9);pane_at(390,280);
    assert(close(ldf32(pane+0x54),390.f));  // at the authored place, not the stale 1030
    assert(hud_pane_drawn());
    // HUD effects inherit the fade of their pane's ancestors, even at the original aspect.
    mode(aspect::kOriginal);pane_at(390,280);capture();
    st8(emitter+0x247,200); faded_pane=root;
    hud_alpha=.5f; draw(7); assert(drawn_alpha==100);
    hud_alpha=0.f; unsigned before=draws; draw(7); assert(draws==before);
    // Hidden effects still simulate; showing the HUD draws the same emitter at its original alpha.
    hud_alpha=1.f; draw(7); assert(draws==before+1 && drawn_alpha==200);
    // World and DRC groups never inherit the TV HUD fade.
    hud_alpha=0.f;
    for(unsigned group:{0u,6u,11u,12u}) {before=draws;draw(group);assert(draws==before+1 && drawn_alpha==200);}
    hud_alpha=.25f;
    for(unsigned group:{7u,8u,9u,10u}) {draw(group);assert(drawn_alpha==50);}
    hud_alpha=1.f;
    own_layout();
    std::strcpy((char*)mem::ptr(pane+0x80),"L_Arrow_00");pane_at(390,280);capture();faded_pane=root;
    // A recycled pane address with another name must not move an old emitter.
    hud_alpha=0.f; before=draws;
    std::strcpy((char*)mem::ptr(pane+0x80),"reused");pane_at(-500,-300);draw(7);
    assert(drawn[3]==0&&drawn[7]==0);
    assert(draws==before+1 && drawn_alpha==200); // recycled panes must not hide unrelated effects

    // Contended shared TV+DRC layout draws release the guest core (BlockingScope) while waiting
    // on g_shared_draw_mu, while the uncontended fast path never calls block_begin/block_end.
    st32(root + 0x14, root + 0x14);
    tall_gamepad::set_runtime_drc_size(1240, 1080);
    aspect::layout_root_target(root, 0x100, true, false);
    aspect::layout_root_target(root, 0x200, false, true);
    block_begins = 0; block_ends = 0;
    {
        Cpu c{}; c.r[3] = root; c.r[4] = 0x100;
        hook_02877100(&c);
        assert(block_begins.load() == 0 && block_ends.load() == 0);
    }
    pause_draw = true; draw_entered = false; release_draw = false;
    std::thread tv_painter([&] {
        Cpu c{}; c.r[3] = root; c.r[4] = 0x100;
        hook_02877100(&c);
    });
    while (!draw_entered.load(std::memory_order_acquire)) std::this_thread::yield();
    std::thread drc_painter([&] {
        Cpu c{}; c.r[3] = root; c.r[4] = 0x200;
        hook_02877100(&c);
    });
    while (block_begins.load(std::memory_order_acquire) == 0) std::this_thread::yield();
    assert(block_ends.load(std::memory_order_acquire) == 0);
    release_draw.store(true, std::memory_order_release);
    tv_painter.join();
    drc_painter.join();
    assert(block_begins.load() == 1 && block_ends.load() == 1);
    tall_gamepad::set_runtime_drc_size(0, 0);

}

namespace guestmods::maphud { bool hide_pane(uint32_t) { return false; } }  // map/HUD bridge (mods/map_hud.cpp)
