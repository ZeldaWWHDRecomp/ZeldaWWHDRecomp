// Context buttons (mods/context_buttons.h): which buttons show, with which word or item, in each
// situation the touch controls meet. No game files.
#include "mods/context_buttons.h"

#include <cassert>
#include <cstring>
#include <initializer_list>

using namespace mods::playctx;
using namespace mods::ctxbtn;

namespace {
// Link on foot at Outset, nothing in reach: the sword on B, crouch on ZR, bow / Picto Box / telescope on X / Y / R
PlayContext walking() {
    PlayContext c;
    c.flags = kInGame | kLink | kInPlay | kHasWindWaker;
    c.b_action = kActSword;
    c.zr_action = kActCrouch;
    c.x_item = kItemBow;
    c.y_item = kItemPictoBox;
    c.r_item = kItemTelescope;
    c.item_in_hand = kHandNone;
    c.proc = 0x04;
    return c;
}
// exactly these buttons show
void only(const Buttons& b, std::initializer_list<Button> shown) {
    for (int i = 0; i < kCount; i++) {
        bool want = false;
        for (Button s : shown) want |= s == i;
        assert(b.b[i].shown == want);
    }
}
void action(const Buttons& b, Button i, uint8_t code) { assert(b[i].shown && b[i].kind == Kind::kAction && b[i].label == code); }
void item(const Buttons& b, Button i, uint8_t number) { assert(b[i].shown && b[i].kind == Kind::kItem && b[i].label == number); }
}  // namespace

static void off_and_menus() {
    // no Quest Log yet (title screen, file select): the full pad, no context rules
    PlayContext c;
    Buttons b = context_buttons(c);
    assert(!b.active);
    for (const ButtonView& v : b.b) assert(v.shown);
    // the pause menu and the item screen use every button
    c = walking();
    c.flags |= kMenu;
    c.flags &= ~kInPlay;
    b = context_buttons(c);
    assert(!b.active);
    for (const ButtonView& v : b.b) assert(v.shown);
}

static void walking_around() {
    PlayContext c = walking();
    Buttons b = context_buttons(c);
    assert(b.active && !b.tap_continues);
    // nothing to do with A: no A
    only(b, {kB, kX, kY, kR, kZR, kZL, kPlus, kStickR, kDpadUp});
    action(b, kB, kActSword);
    action(b, kZR, kActCrouch);
    item(b, kX, kItemBow);
    item(b, kY, kItemPictoBox);
    item(b, kR, kItemTelescope);
    // facing a person: A says Speak; facing a door: Open
    c.a_action = kActSpeak;
    c.attention_type = kAttnTalk;
    action(context_buttons(c), kA, kActSpeak);
    c.a_action = kActOpen;
    c.attention_type = kAttnDoor;
    action(context_buttons(c), kA, kActOpen);
    // no Wind Waker yet: no d-pad up; an empty item button: hidden; B hidden by the game: hidden
    c.flags &= ~kHasWindWaker;
    c.y_item = kItemNone;
    c.b_action = kActHidden;
    b = context_buttons(c);
    assert(!b[kDpadUp].shown && !b[kY].shown && !b[kB].shown && b[kA].shown);
    // the album's "nothing" on A is no action
    c.a_action = kActAlbumNothing;
    assert(!context_buttons(c)[kA].shown);
}

static void carrying_a_pot() {
    PlayContext c = walking();
    c.a_action = kActLift;
    c.attention_type = kAttnCarry;
    c.lift_kind = kThingRock;
    action(context_buttons(c), kA, kActLift);
    assert(context_buttons(c)[kA].variant == kThingRock);  // the picture: Link lifting the rock
    // lifted: A throws, ZR sets it down, and B (the game says sword) throws too
    c.a_action = kActThrow;
    c.zr_action = kActDrop;
    assert(carrying(c));
    c.held_kind = kThingBigPot;
    const Buttons b = context_buttons(c);
    action(b, kA, kActThrow);
    action(b, kB, kActThrow);
    action(b, kZR, kActDrop);
    // the pictures: Link with the big pot he holds (Throw, Drop), whatever A would lift no longer counts
    assert(b[kA].variant == kThingBigPot && b[kB].variant == kThingBigPot && b[kZR].variant == kThingBigPot);
    // a Bokoblin's club is no pot: B keeps the club
    c.b_action = kActBokoStick;
    assert(!carrying(c));
    action(context_buttons(c), kB, kActBokoStick);
    assert(context_buttons(c)[kB].variant == 0);  // (no variant for other actions)
}

// the save question after a game over: A takes the button the cursor is on; the taps go to the question itself
static void game_over_question() {
    PlayContext c = walking();
    c.flags = kInGame | kLink | kQuestion;
    c.question_shown = 3;
    const Buttons b = context_buttons(c);
    action(b, kA, kActChoose);
    for (int i = kB; i < kCount; i++) assert(!b[Button(i)].shown);
    c.question_shown = 0;  // (the flag without a drawn button: the usual rules)
    assert(context_buttons(c)[kZL].shown);
    // as the game runs it: dGameover_c sets dMenu_flag while it asks (kMenu); the question's rule still holds
    // (the menu's full pad showed on the phone, and the taps weren't the question's)
    c.flags = kInGame | kMenu | kQuestion;
    c.question_shown = 3;
    const Buttons m = context_buttons(c);
    assert(m.active);
    action(m, kA, kActChoose);
    for (int i = kB; i < kCount; i++) assert(!m[Button(i)].shown);
    // the window closed, the menu flag alone: the full pad
    c.question_shown = 0;
    for (int i = 0; i < kCount; i++) assert(context_buttons(c)[Button(i)].shown);
    // no Quest Log: the full pad, question or not
    c.flags = kMenu | kQuestion;
    c.question_shown = 3;
    assert(!context_buttons(c).active && context_buttons(c)[kZL].shown);
}

static void swimming_around() {
    PlayContext c = walking();
    c.player_status0 = kSt0Swim;
    c.mode_flags = kModeSwim;
    c.zr_action = kActNone;
    const Buttons b = context_buttons(c);
    // no sword, no items, no first person and no Wind Waker in water; targeting and the menu stay
    only(b, {kZL, kPlus});
    // an action the water offers (climbing out) still shows on A
    c.a_action = kActClimb;
    action(context_buttons(c), kA, kActClimb);
}

static void on_a_ladder() {
    PlayContext c = walking();
    c.mode_flags = kModeLadder;
    c.player_status0 = kSt0Ladder;
    c.a_action = kActLetGo;
    const Buttons b = context_buttons(c);
    action(b, kA, kActLetGo);
    assert(!b[kB].shown && !b[kX].shown && !b[kStickR].shown && !b[kDpadUp].shown);
    // hanging in the boat is getting ready to sail, not climbing
    c.mode_flags = kModeHang | kModeInShip;
    c.player_status0 = kSt0ShipRide;
    assert(!climbing(c));
    const Buttons s = context_buttons(c);
    assert(s[kB].shown && s[kDpadLeftRight].shown);
    // in the boat only the boat's items: the telescope yes, the Picto Box (also allowed) yes, the Skull Hammer no
    c.y_item = 0x33;
    assert(!context_buttons(c)[kY].shown && context_buttons(c)[kR].shown);
}

static void aiming_the_bow() {
    PlayContext c = walking();
    c.player_status0 = kSt0BowAim | kSt0FirstPerson;
    c.item_in_hand = kItemBow;
    c.ready_item_button = 0;
    c.a_action = kActPutAway;
    c.b_action = kActReturn;
    assert(aiming(c) && item_in_hand(c));
    const Buttons b = context_buttons(c);
    // shoot with the bow's own button, B / A put it away; no menu while aiming
    item(b, kX, kItemBow);
    action(b, kA, kActPutAway);
    action(b, kB, kActReturn);
    assert(!b[kPlus].shown && b[kZL].shown);
}

static void picto_box() {
    PlayContext c = walking();
    c.player_status1 = kSt1PictoAim;
    c.zr_action = kActPictoAim;  // ZR: to the album
    c.b_action = kActReturn;
    c.a_action = kActNone;
    c.flags |= kPictoFinder | kZoomBar | kMessage;  // (hud_gate's message: the scope status, seen live 11)
    c.scope_mesg_status = 11;
    c.zoom_kind = 1;
    Buttons b = context_buttons(c);
    // A takes the photo (the game's byte is empty there), B goes back, ZR the album; nothing else
    only(b, {kA, kB, kZR});
    action(b, kA, kActTakePhoto);
    action(b, kB, kActReturn);
    action(b, kZR, kActPictoAim);
    // its album: A chooses, the d-pad turns the photos
    c.player_status1 = 0;
    c.flags = (c.flags & ~(kPictoFinder | kZoomBar)) | kAlbum;
    c.zr_action = kActPictoAlbum;
    c.a_action = kActChoose;
    b = context_buttons(c);
    only(b, {kA, kB, kZR, kDpadLeftRight});
    action(b, kA, kActChoose);
    // the telescope: B and its own button put it away; no targeting, first person or menu
    c = walking();
    c.player_status0 = kSt0Telescope;
    c.b_action = kActReturn;
    b = context_buttons(c);
    only(b, {kB, kR});
    item(b, kR, kItemTelescope);
    // as the game really has it: its message status stays at the scope's own state (11) all the time there, which
    // reads as a talk; the telescope's buttons stay (not the talk's lone A)
    c.flags = (c.flags & ~kInPlay) | kMessage | kZoomBar;
    c.mesg_status = c.scope_mesg_status = 11;
    c.b_action = kActReturn;
    b = context_buttons(c);
    only(b, {kB, kR});
    item(b, kR, kItemTelescope);
    assert(!jump_buttons(c, true, true));
    // its own text (Aryll on Outset) waiting for A: A goes on, B and the item stay
    c.flags |= kKeyIcon | kMsgWindow;
    c.mesg_status = c.scope_mesg_status = 10;
    b = context_buttons(c);
    only(b, {kA, kB, kR});
    action(b, kA, kActNext);
    // ... but in an event the talk rule decides
    c.flags |= kEvent;
    b = context_buttons(c);
    only(b, {kA});
}

static void talking_to_someone() {
    PlayContext c = walking();
    c.flags = kInGame | kLink | kEvent | kMessage | kMsgWindow | kKeyIcon;
    c.a_action = c.b_action = c.zr_action = kActNone;  // the game clears its prompts in a talk
    Buttons b = context_buttons(c);
    // A goes on (Next; the game's byte is empty), nothing else; a tap goes on too
    only(b, {kA});
    action(b, kA, kActNext);
    assert(b.tap_continues);
    // with tap to continue (touch), A itself goes; with the event fast forward on, ZR fast-forwards
    b = context_buttons(c, {true, true});
    only(b, {kZR});
    assert(b[kZR].kind == Kind::kFastForward);
    // the text still being written (no key icon): A shows, but a tap is not yet "go on"
    c.flags &= ~kKeyIcon;
    b = context_buttons(c, {false, true});
    assert(!b.tap_continues && b[kA].shown);
    // a choice: A takes the line, no B (the game ignores it in yes / no)
    c.flags |= kChoice;
    c.choice_count = 2;
    b = context_buttons(c);
    only(b, {kA});
    action(b, kA, kActChoose);
    // the auction's number entry: A takes it, B cancels
    c.flags = (c.flags & ~kChoice) | kNumberEntry;
    b = context_buttons(c);
    only(b, {kA, kB});
    action(b, kB, kActCancel);
}

static void in_a_shop() {
    // Beedle's shop as traced live: the item choice prompts A Choose / B Cancel, message status 14
    PlayContext c = walking();
    c.flags = kInGame | kLink | kEvent | kMessage | kMsgWindow | kShop;
    c.mesg_status = 14;
    c.a_action = kActChoose;
    c.b_action = kActCancel;
    c.zr_action = kActNone;
    const Buttons b = context_buttons(c);
    // choosing an item: A takes it, B leaves the shop; no items, sword or menu
    only(b, {kA, kB});
    action(b, kA, kActChoose);
    action(b, kB, kActCancel);
}

static void cutscenes_and_fades() {
    PlayContext c = walking();
    c.flags = kInGame | kLink | kEvent;  // a cutscene without text
    only(context_buttons(c), {});
    const Buttons ff = context_buttons(c, {true, false});
    only(ff, {kZR});
    assert(ff[kZR].kind == Kind::kFastForward);
    // a fade or a stage change: nothing to press
    c.flags = kInGame | kLink | kFade;
    only(context_buttons(c), {});
    c.flags = kInGame | kLink | kStageChange;
    only(context_buttons(c), {});
    // ... but text over a fade still goes on
    c.flags = kInGame | kLink | kFade | kEvent | kMessage | kKeyIcon;
    only(context_buttons(c), {kA});
    // another actor controlled (the Seagull): nothing from Link's rules
    c.flags = kInGame;
    only(context_buttons(c), {});
}

static void wind_compass() {
    PlayContext c = walking();
    c.flags = kInGame | kLink | kEvent | kWindCompass;
    c.a_action = c.b_action = kActNone;
    const Buttons b = context_buttons(c);
    only(b, {kA, kB});
    action(b, kA, kActChoose);
    action(b, kB, kActReturn);
}

// conducting the Wind Waker (d-pad up): the game runs it as an event (procTactWait_init) with
// "Return" on B; B puts the baton away. It must not fall under the cutscene rule (no buttons).
static void conducting_the_wind_waker() {
    PlayContext c = walking();
    c.flags = kInGame | kLink | kEvent | kHasWindWaker;  // dComIfGp_event_compulsory: not in play
    c.player_status1 = kSt1Conduct;
    c.a_action = kActNone;
    c.b_action = kActReturn;
    c.zr_action = kActNone;
    Buttons b = context_buttons(c);
    assert(b.active && !b.tap_continues);
    only(b, {kB});
    action(b, kB, kActReturn);
    // the fast forward doesn't take over: the baton screen isn't a scene
    only(context_buttons(c, {true, true}), {kB});
    // on the boat too
    c.player_status0 = kSt0ShipRide;
    c.mode_flags = kModeInShip;
    only(context_buttons(c), {kB});
    // a song lesson the game doesn't let Link leave: no Return on B, no B
    c.b_action = kActNone;
    only(context_buttons(c), {});
    c.b_action = kActHidden;
    only(context_buttons(c), {});
    // a lesson's text over the baton: the talk rule (A goes on)
    c.b_action = kActReturn;
    c.flags |= kMessage | kMsgWindow | kKeyIcon;
    c.mesg_status = 6;
    only(context_buttons(c), {kA});
    // the duets with Makar / Medli (#1052): their score waits for the baton as a message (INPUT, 21): the
    // baton's rule, not the talk's lone A
    c.flags = kInGame | kLink | kEvent | kHasWindWaker | kMessage | kMsgWindow;
    c.mesg_status = kMesgInput;
    c.b_action = kActNone;
    only(context_buttons(c), {});
    c.b_action = kActReturn;
    only(context_buttons(c), {kB});
    c.mesg_status = 6;  // their lines: the talk rule
    only(context_buttons(c), {kA});
    char buf[64];
    c = walking();
    c.flags = kInGame | kLink | kEvent;
    c.player_status1 = kSt1Conduct;
    c.a_action = kActNone;
    c.b_action = kActReturn;
    format(context_buttons(c), buf, sizeof buf);
    assert(!strcmp(buf, "B:07"));
}

// the same way back elsewhere: any event screen (no text) where the game puts Return / Cancel on B
// keeps B, and so does another controlled actor (the Seagull...); a cutscene's leftover sword doesn't
static void ways_back() {
    PlayContext c = walking();
    c.flags = kInGame | kLink | kEvent;
    c.a_action = kActNone;
    c.b_action = kActReturn;
    only(context_buttons(c), {kB});
    action(context_buttons(c), kB, kActReturn);
    c.b_action = kActCancel;
    action(context_buttons(c), kB, kActCancel);
    c.b_action = kActSword;
    only(context_buttons(c), {});
    // a talk: the message box's own rule (A goes on), no B
    c.b_action = kActReturn;
    c.flags |= kMessage | kMsgWindow | kKeyIcon;
    c.mesg_status = 6;
    only(context_buttons(c), {kA});
    // another actor controlled
    c = walking();
    c.flags = kInGame;
    c.b_action = kActReturn;
    only(context_buttons(c), {kB});
    // a fade: nothing (a stale Return mustn't flash up)
    c = walking();
    c.flags = kInGame | kLink | kFade | kEvent;
    c.b_action = kActReturn;
    only(context_buttons(c), {});
}

static void trace_format() {
    char buf[160];
    format(context_buttons(PlayContext{}), buf, sizeof buf);
    assert(!strcmp(buf, "all"));
    PlayContext c = walking();
    c.a_action = kActLift;
    format(context_buttons(c), buf, sizeof buf);
    assert(!strcmp(buf, "A:04 B:35 X:i27 Y:i23 R:i20 ZR:0F ZL + R3 Up"));
    c.flags = kInGame | kLink | kEvent | kKeyIcon;
    format(context_buttons(c, {true, true}), buf, sizeof buf);
    assert(!strcmp(buf, "ZR:ff tap"));
}

static void item_rules() {
    PlayContext c = walking();
    assert(item_usable(c, kItemBow) && !item_usable(c, kItemNone));
    c.player_status0 = kSt0Rope;  // on the grappling hook's rope: only the hook
    assert(item_usable(c, kItemGrapplingHook) && !item_usable(c, kItemBow));
    c.player_status0 = kSt0Crawl;
    assert(!item_usable(c, kItemGrapplingHook));
    c.player_status0 = 0;
    c.minigame = 1;  // the sailing minigame: sails and the telescope
    assert(item_usable(c, kItemSail) && item_usable(c, kItemTelescope) && !item_usable(c, kItemBow));
    c.minigame = 0;
    c.player_status0 = kSt0ShipRide;  // on the boat: bait and Hyoi Pear stay (#1051), the Deku Leaf doesn't
    assert(item_usable(c, 0x82) && item_usable(c, 0x83) && item_usable(c, 0x2C) && !item_usable(c, kItemDekuLeaf));
}

// P6: the on-screen Jump and Moon jump buttons
static void jump_buttons_shown() {
    PlayContext c = walking();
    assert(jump_buttons(c, false, false) == 0);
    assert(jump_buttons(c, true, false) == kShowJump);
    assert(jump_buttons(c, true, true) == (kShowJump | kShowMoonJump));
    assert(jump_buttons(c, false, true) == kShowMoonJump);
    // swimming, climbing, hanging: Jump anywhere does nothing there, the moon jump lifts him out
    PlayContext w = walking();
    w.player_status0 |= kSt0Swim;
    w.mode_flags |= kModeSwim;
    assert(jump_buttons(w, true, true) == kShowMoonJump);
    PlayContext l = walking();
    l.mode_flags |= kModeLadder;
    assert(jump_buttons(l, true, false) == 0);
    // the boat's own "hang" is no climbing: Jump stays
    PlayContext b = walking();
    b.mode_flags |= kModeHang | kModeInShip;
    assert(jump_buttons(b, true, false) == kShowJump);
    // cutscenes and talks (not in play), menus, fades, the title screen: none
    for (uint32_t f : {kEvent, kMenu, kFade, kStageChange}) {
        PlayContext e = walking();
        e.flags = (e.flags | f) & ~kInPlay;
        assert(jump_buttons(e, true, true) == 0);
    }
    PlayContext t;
    assert(jump_buttons(t, true, true) == 0);
    // the Picto Box (aiming, finder, album) and the telescope: none
    PlayContext p = walking();
    p.player_status1 |= kSt1PictoAim;
    assert(jump_buttons(p, true, true) == 0);
    PlayContext a = walking();
    a.flags |= kAlbum;
    assert(jump_buttons(a, true, true) == 0);
    PlayContext s = walking();
    s.player_status0 |= kSt0Telescope;
    assert(jump_buttons(s, true, true) == 0);
    // another actor controlled (no Link): none
    PlayContext n = walking();
    n.flags &= ~kLink;
    assert(jump_buttons(n, true, true) == 0);
}

// #1075: minigames played on A, where the game puts no word on A
static void minigames_on_a() {
    char buf[96];
    auto shows_a = [&](const PlayContext& c) {
        const Buttons b = context_buttons(c);
        return b[kA].shown;
    };
    // Sploosh Kaboom: the board's game runs in an event in the Kaisen room, no minigame type, no text
    PlayContext c;
    c.flags = kInGame | kLink | kEvent;
    assert(!shows_a(c));  // an ordinary cutscene: nothing
    memcpy(c.stage, "Kaisen", 6);
    format(context_buttons(c), buf, sizeof buf);
    assert(!strcmp(buf, "A"));
    c.flags |= kKeyIcon;  // Salvatore talks: A goes on, as in any talk
    format(context_buttons(c), buf, sizeof buf);
    assert(!strcmp(buf, "A:19 tap"));
    // ... and when the game hands Link back between rounds
    c = walking();
    memcpy(c.stage, "Kaisen", 6);
    assert(shows_a(c) && context_buttons(c)[kA].kind == Kind::kPlain);
    // the Barrel Shoot (the cannon, type 3) and the mail sorting (type 7): in an event, with another actor, in play
    for (uint8_t type : {3, 7}) {
        c = PlayContext{};
        c.minigame = type;
        c.flags = kInGame | kLink | kEvent;
        assert(shows_a(c));
        c.flags = kInGame | kEvent;  // the cannon controlled
        assert(shows_a(c));
        c = walking();
        c.minigame = type;
        assert(shows_a(c));
    }
    // other minigame types keep the game's own A: the sailing course (1) shows none while A has no word
    c = walking();
    c.minigame = 1;
    assert(!shows_a(c));
    // the game's word wins where it has one
    c = walking();
    c.minigame = 7;
    c.a_action = kActThrow;
    assert(context_buttons(c)[kA].kind == Kind::kAction && context_buttons(c)[kA].label == kActThrow);
}

int main() {
    jump_buttons_shown();
    off_and_menus();
    walking_around();
    carrying_a_pot();
    game_over_question();
    swimming_around();
    on_a_ladder();
    aiming_the_bow();
    picto_box();
    talking_to_someone();
    in_a_shop();
    cutscenes_and_fades();
    wind_compass();
    conducting_the_wind_waker();
    ways_back();
    item_rules();
    minigames_on_a();
    trace_format();
    return 0;
}
