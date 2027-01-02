// SPDX-License-Identifier: MPL-2.0
// From Galvakron/ZeldaWWHDRecompMP 8a4400d (MPL-2.0), co-op work by AsadSi and Galvakron; adapted to this port.
//
// Online co-op (docs/online-coop.md): Link's pose as he is drawn, and puppets that show another player's pose.
// A pose is every joint matrix of every model Link drew in one logic step, relative to his place and heading.
// A puppet is our own copy of each of Link's models (made beside his, on his heap, as he is created), its joint
// matrices written from a pose and entered for drawing after him: no player logic, no process of its own.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Cpu;

namespace mods::coop {

// puppets: other players drawn (the direct transport and a party use 3; strangers more, GAPS C11); each made only
// when shown (its kit on a heap of its own over the port's memory)
constexpr size_t kPoseBudget = 1100;  // a packed pose's most bytes: the server's (online/proto kMaxPoseBlob)
constexpr int kPuppets = 31;  // (32 players an instance: GAPS C11)

struct Joint { int16_t q[4], t[3]; uint8_t s; };  // rotation (x32767), translation (x8), uniform scale (x64)
constexpr uint8_t kHeld = 0xFF;  // a model's k: one Link makes as he takes it out (his sword, an item), by its file
struct Model {
    uint8_t k = 0;            // Link's model by creation order, or kHeld
    uint16_t file = 0;        // kHeld: its file in Link's archive, made with these differed-list flags
    uint32_t diff = 0;
    uint32_t shown = ~0u;     // its materials shown (the sheath's blade...)
    float brk = -1;           // kHeld: a bomb's fuse warning, the frame of Link's bomb brk it drew with (-1: none)
    std::vector<Joint> j;
};
struct Pose {
    char stage[8] = {};
    int8_t room = 0;
    uint8_t flags = 0;           // kOnDeck: pos is ship-local (step 3)
    float pos[3] = {};
    int16_t yaw = 0;
    uint16_t proc = 0, equip = 0;
    std::vector<Model> models;
    // the sword's trail (daPy_swBlur_c, Link +0x73EC) while it shows: its fade, index, colour, top rate, then 60 base
    // and 60 tip points relative to his place and heading (x4)
    int32_t trail = 0, trail_idx = 0, trail_color = 0;
    float trail_top = 0;
    std::vector<int16_t> trail_pts;
    // the hookshot's chain while it flies (daHookshot_c): its links, their root (Link +0x72F0) relative to his place and
    // heading (x4), their angle (x; y relative to his heading)
    uint16_t chain = 0;
    int16_t chain_root[3] = {}, chain_angle[2] = {};
    // the grappling hook's rope (daHimo2's line, +0x204C): its width and points relative to his place and heading (x4)
    float rope_width = 0;
    std::vector<int16_t> rope_pts;
    // (kSailing) the boat he rides, in the world; (kOnFriend) pos and yaw are local to party member deck_of's boat (C16)
    float boat[3] = {};
    int16_t boat_yaw = 0;
    uint8_t deck_of = 0xFF;
    // (kSailing) his boat's sail (daGrid_c, the cloth: an actor of its own, drawn by its own packet, not a model in the
    // pose): its place in the boat's frame, its angles, height scale and furl (as the boat sets them each step), the
    // boat's sail angle and whether the sail is up (daShip_c mSailAngle, daSFLG_SAIL_ON) (coop_sync.cpp, sails)
    struct Sail {
        int16_t rel[3] = {}, angle[3] = {};
        uint8_t scale_y = 0, furl = 255;  // (x100, x255)
        int16_t sail_angle = 0;
        uint8_t on = 0;
    } sail;
    static_assert(sizeof(Sail) == 18, "packed as 17 bytes, its fields one by one");
    // (C22) the emote his Link plays (coop_emotes.h): its id (0 none), how far it is (seconds) and its weight over his
    // own pose (x255). The models' joints above are without it: each game puts the clip on as it draws him
    uint8_t emote = 0, emote_w = 0;
    float emote_s = 0;
};
// a pose's flags: on Tetra's ship's deck; Medli flying; Link flashing red (hurt); riding his boat; standing on a
// friend's boat. Bits 5 and 6-7 hold no flag: the character (below) lives in bits 6-7, apart from every flag (it was
// bits 4-5 once, where Tetra and Zelda read as kOnFriend); an older game reads bits 4-5 and sees Link there
constexpr uint8_t kOnDeck = 0x01, kFlying = 0x02, kHurt = 0x04, kSailing = 0x08, kOnFriend = 0x10;
constexpr uint8_t kAllFlags = kOnDeck | kFlying | kHurt | kSailing | kOnFriend;
constexpr int kCharShift = 6;
constexpr uint8_t kCharMask = 3 << kCharShift;
// the character a pose's flags carry, and flags with one put in (0 Link .. 3 Zelda, below)
constexpr int char_of(uint8_t flags) { return flags >> kCharShift & 3; }
constexpr uint8_t with_char(uint8_t flags, int ch) { return (uint8_t)((flags & ~kCharMask) | (ch & 3) << kCharShift); }
static_assert(!(kCharMask & kAllFlags), "a pose's character bits overlap a flag");

// the bytes of a pose (the recorder's frame and the network's), and back
void pack(const Pose& p, std::string& out);
bool unpack(const uint8_t* d, size_t n, Pose& p, size_t* used = nullptr);

// a pose between two, t 0..1: the place, the heading the short way, and each joint of the models both have
void blend(const Pose& a, const Pose& b, float t, Pose& out);

// the real Link's pose from his last draw (step() asks for a new one each logic step); false until one is taken
bool own_pose(Pose& out);
// what puppet i shows: a pose drawn at a place and heading (nullptr: hidden), in a tunic (0 green, 1 red, 2 blue, 3 purple)
// see_through: drawn at half opacity, after the opaque world (a player outside the party, when the player chose so)
void show(int i, const Pose* p, const float pos[3], int16_t yaw, int tunic = 0, bool see_through = false);
// puppet i's player left: hidden, and its kit (its copies of Link's models, on a heap of its own) given back at the
// next step
void release(int i);
// a full save state was loaded (savestate.cpp, after the game's memory is put back): what the puppets keep in the game's
// memory is forgotten; they are drawn again once Link is made again
void state_loaded();
// this game's own Link's tunic while a session is on (-1: none, his own clothes)
void own_tunic(int tunic);
// puppet i's player's look (link_appearance::encode; empty: the game's colours): drawn with its tunic where the look
// leaves the tunic as it is
void puppet_look(int i, const std::vector<uint8_t>& record);
// who this game plays as (0 Link, 1 Tetra, 2 Medli, 3 Princess Zelda): drawn in Link's place here, and the others see
// it (a pose's flags, bits 6-7: char_of)
constexpr int kCharacters = 4;
constexpr const char* kCharacterNames[kCharacters] = {"Link", "Tetra", "Medli", "Zelda"};
void own_character(int ch);
// Link's body among his models (his creation order; -1 until he is drawn): what a cheap puppet poses (C13)
int body_model();
// ... and its materials a whole entry of him draws (a pose's Model::shown): all but his face, drawn in passes before it
uint32_t body_shown();
int own_char();
// a sound effect Link's voice starts (JA_SE_LK_V_*: 0x1800 + the variant daPy_lk_c::voiceStart picks) as character `ch`
// says it: hers (Medli's MD_*; Tetra and Zelda Zelda's ZL_*), 0 none (she has nothing for it); any other sound as it is
uint32_t char_voice(uint32_t id, int ch);
// a character's model whose view this draw already calculated (for her face, before her entry): its entry's view
// calc is skipped (interp.cpp's J3DModel::viewCalc hook)
bool view_done(uint32_t model);

// (C22) J3DModel::viewCalc (interp.cpp's hook) of a model: if it is one of this game's Link's while his emote plays,
// its joints are posed with the emote (true) until own_view_end() puts his own back, right after the calculation
bool own_view_begin(uint32_t model);
void own_view_end();

// a particle effect Link started (dPa_control_c::set while he executes), relative to his place and heading
struct Effect { uint16_t id; int16_t at[3], angle[3]; };
void link_executes(uint32_t link);       // camera.cpp's daPy_Execute hook: Link (0 when he is done)
uint32_t executing();                    // Link while his execute runs, else 0
void particle(Cpu* c);                   // extras.cpp's dPa_control_c::set hook, before it runs
std::vector<Effect> take_effects();      // this step's, for the other players
void effect_at(Cpu* c, const Effect& e, const float pos[3], int16_t yaw);  // one of theirs, at a puppet

// each logic step (extras.cpp): the test aids WWHD_COOP_RECORD=<file> and WWHD_COOP_GHOST=<file>[@dx,dz]
void step(Cpu* c, uint32_t link, bool on);
// fopAc_Draw(actor) (interp.cpp's hook calls it in place of the original): Link's items into his pose, the puppets'
// hookshot chains
void actor_draw(Cpu* c);

}  // namespace mods::coop
