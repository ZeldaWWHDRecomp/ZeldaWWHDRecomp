// Music, Sound effects, Voices and Ambience volumes (Settings > Audio).
//
// Master volume scales the finished mix, where music and effects are one signal. These volumes act
// earlier, inside the game's two sound engines, on top of the volumes the game sets itself (fades,
// ducking while someone talks, the pause menu), which keep working:
//
// - JAudio, the GameCube engine, plays the field, dungeon and battle music as sequences and nearly
//   all sound effects (which come out of one more sequence, the effect sequence).
//   - An effect's volume is computed in sendSeAllParameter (02806824) as the product of its own
//     volumes and its category's volume (seCategoryVolume[id >> 12]). The game rewrites the category
//     volumes itself (talking, menus), so the hook scales them only for the call. The kind of an
//     effect comes from its name in the game's sound table (hdBridgeLookupName 0202B87C, the lookup
//     the HD bridge uses): JA_SE_CV_* and JA_SE_LK_V_* are voices; JA_SE_ATM_*, JA_SE_SEA_*,
//     JA_SE_SEASHORE_* and JA_SE_MAGMA_* ambience; everything else an effect.
//   - A sequence's volume is the product of its inter-volume slots (checkPlayingSeqUpdateMultiplication
//     028094AC). The game leaves slot 8 unused, so the hook lends it the Music volume for the call.
//     That product is only recomputed while the sequence's volume flag (0x40000) is set, so
//     checkPlayingSeqTrack (028098AC) sets it when the volume moved or another sequence took the slot.
// - NW4F, the HD engine, plays cutscene and boss music streams, item fanfares and the sounds the HD
//   version replaced. It sets each player's channel volumes every frame (hdPlayerSetChannelVolume
//   0289765C); its players are looked up by name (hdPlayerGetNamedPlayer 0289419C): PLAYER_SEQ_BGM,
//   PLAYER_STRM_BGM and PLAYER_STRM_SUB_BGM follow Music, the others Sound effects.
//
// An effect already playing once keeps the volume it started with; held and looping sounds follow a
// change at once. WWHD_AUDIO_MIX_TRACE=1 logs each sound the first time it is classed.
// Listed in tools/recomp/hooks_audio_mix.txt.
#include <atomic>
#include <cstdlib>
#include <cstring>

#include "audio_mix.h"
#include "guest_addr.h"
#include "runtime.h"

extern "C" void f_02806824_orig(Cpu* c);
extern "C" void f_028098AC_orig(Cpu* c);
extern "C" void f_028094AC_orig(Cpu* c);
extern "C" void f_0289419C_orig(Cpu* c);
extern "C" void f_0289765C_orig(Cpu* c);

namespace audio {
namespace {

bool trace() {
    static const bool on = getenv("WWHD_AUDIO_MIX_TRACE") != nullptr;
    return on;
}
float volume(Sound kind) { return sound_volume(kind); }
float scaled(uint32_t bits, float factor) { return u32_as_f32(bits) * factor; }

// ---- JAudio: effects

constexpr uint32_t kSeCategoryVolume = 0x104B501C;  // be<f32>* seCategoryVolume, 8 categories
constexpr uint32_t kSeSequenceHandle = 0x104B5018;  // JAISound* audioSeSequenceHandle
constexpr uint32_t kBridgeArchive = 0x0202C54C;     // hdBridgeArchive()
constexpr uint32_t kBridgeLookupName = 0x0202B87C;  // hdBridgeLookupName(archive, id) -> name
constexpr uint32_t kSoundId = 8;                    // JAISound::mSoundID
constexpr int kSeCategories = 8;

bool starts(const char* name, const char* prefix) { return !strncmp(name, prefix, strlen(prefix)); }

// The kind of an effect, from its name in the game's sound table, cached per id (effect ids are 16-bit).
uint8_t g_effect_kind[0x10000];  // Sound + 1; 0: not looked up yet (game thread only)
Sound effect_kind(Cpu* c, uint32_t id) {
    if (id > 0xFFFF) return Sound::kEffects;
    if (uint8_t known = g_effect_kind[id]) return Sound(known - 1);
    const uint32_t archive = guest_call(c, GC(kBridgeArchive));
    if (!archive) return (id >> 12) == 4 ? Sound::kVoices : Sound::kEffects;  // sound table not loaded yet
    char name[48] = {};
    if (const uint32_t text = guest_call(c, GC(kBridgeLookupName), {archive, id}))
        for (size_t i = 0; i + 1 < sizeof name && (name[i] = char(ld8(text + uint32_t(i)))); i++) {}
    Sound kind = Sound::kEffects;
    if (starts(name, "JA_SE_CV_") || starts(name, "JA_SE_LK_V_")) kind = Sound::kVoices;
    else if (starts(name, "JA_SE_ATM_") || starts(name, "JA_SE_SEA_") || starts(name, "JA_SE_SEASHORE_") ||
             starts(name, "JA_SE_MAGMA_"))
        kind = Sound::kAmbience;
    else if (!name[0] && (id >> 12) == 4) kind = Sound::kVoices;  // unnamed: category 4 is the voices
    g_effect_kind[id] = uint8_t(int(kind) + 1);
    if (trace()) LOG("[audio-mix] effect %04X %s: %s", id, name[0] ? name : "(no name)", sound_key(kind));
    return kind;
}

// ---- JAudio: sequences

constexpr uint32_t kSeqTrackInfo = 0x104B5094;  // SeqUpdateData* seqTrackInfo
constexpr uint32_t kSeqUpdateSize = 0x50, kActiveTrackFlag = 0x08, kSequence = 0x48;
constexpr uint32_t kVolumeFlag = 0x40000;     // the sequence volume's bit in mActiveTrackFlag
constexpr uint32_t kMusicSlot = 8;            // an inter-volume slot the game never sets
constexpr uint32_t kMoveParaSetSize = 16, kCurrentValue = 4;
constexpr uint32_t kSeqSlots = 64;

uint32_t seq_update(uint32_t index) { return ld32(GD(kSeqTrackInfo)) + index * kSeqUpdateSize; }
bool is_music(uint32_t sequence) { return sequence && sequence != ld32(GD(kSeSequenceHandle)); }

struct Applied {
    uint32_t sequence = 0, changes = ~0u;
};
Applied g_applied[kSeqSlots];  // game thread only

// ---- NW4F players

constexpr int kPlayers = 32;
std::atomic<uint32_t> g_player[kPlayers];
std::atomic<uint8_t> g_player_kind[kPlayers];
std::atomic<int> g_player_count{0};

void remember_player(uint32_t player, Sound kind) {
    const int n = g_player_count.load();
    for (int i = 0; i < n; i++)
        if (g_player[i].load() == player) return;
    if (n == kPlayers) return;
    g_player_kind[n] = uint8_t(kind);
    g_player[n] = player;
    g_player_count = n + 1;
}
bool player_kind(uint32_t player, Sound& kind) {
    const int n = g_player_count.load();
    for (int i = 0; i < n; i++)
        if (g_player[i].load() == player) {
            kind = Sound(g_player_kind[i].load());
            return true;
        }
    return false;
}

}  // namespace
}  // namespace audio

using audio::Sound;

// sendSeAllParameter(JAISound*): an effect's volume, pan, pitch, effect mix and Dolby, sent to its track.
extern "C" void hook_02806824(Cpu* c) {
    const uint32_t sound = c->r[3];
    float factor = audio::volume(Sound::kEffects);
    if (factor != audio::volume(Sound::kVoices) || factor != audio::volume(Sound::kAmbience)) {
        factor = audio::volume(audio::effect_kind(c, ld32(sound + audio::kSoundId)));
        c->r[3] = sound;
    }
    const uint32_t table = ld32(GD(audio::kSeCategoryVolume));
    if (factor == 1.0f || !table) {
        f_02806824_orig(c);
        return;
    }
    uint32_t saved[audio::kSeCategories];
    for (int i = 0; i < audio::kSeCategories; i++) {
        saved[i] = ld32(table + 4 * i);
        st32(table + 4 * i, f32_as_u32(audio::scaled(saved[i], factor)));
    }
    f_02806824_orig(c);
    for (int i = 0; i < audio::kSeCategories; i++) st32(table + 4 * i, saved[i]);
}

// checkPlayingSeqTrack(index): one sequence's frame. Its volume is recomputed only while the volume flag
// is set: set it when Music moved, or another sequence took the slot, since this slot was last scaled.
extern "C" void hook_028098AC(Cpu* c) {
    const uint32_t index = c->r[3];
    if (index < audio::kSeqSlots) {
        const uint32_t update = audio::seq_update(index), sequence = ld32(update + audio::kSequence);
        const uint32_t changes = audio::music_changes();
        audio::Applied& applied = audio::g_applied[index];
        if (applied.sequence != sequence || applied.changes != changes) {
            applied = {sequence, changes};
            if (audio::is_music(sequence))
                st32(update + audio::kActiveTrackFlag, ld32(update + audio::kActiveTrackFlag) | audio::kVolumeFlag);
        }
    }
    f_028098AC_orig(c);
}

// checkPlayingSeqUpdateMultiplication(index, count, mask, parameters, flags, port, output): the product of a
// sequence's slots (mask 0x40000: its volume). Music lends slot 8 its value for the call.
extern "C" void hook_028094AC(Cpu* c) {
    const uint32_t index = c->r[3], count = c->r[4], mask = c->r[5], parameters = c->r[6], flags = c->r[7];
    const float factor = audio::volume(Sound::kMusic);
    if (mask != audio::kVolumeFlag || factor == 1.0f || count <= audio::kMusicSlot ||
        (ld32(flags) & (1u << audio::kMusicSlot)) || index >= audio::kSeqSlots ||
        !audio::is_music(ld32(audio::seq_update(index) + audio::kSequence))) {
        f_028094AC_orig(c);
        return;
    }
    const uint32_t slot = parameters + audio::kMusicSlot * audio::kMoveParaSetSize + audio::kCurrentValue;
    const uint32_t saved = ld32(slot);
    st32(slot, f32_as_u32(audio::scaled(saved, factor)));
    f_028094AC_orig(c);
    st32(slot, saved);
}

// hdPlayerGetNamedPlayer(archive, name) -> player: remembers which players carry music.
extern "C" void hook_0289419C(Cpu* c) {
    const uint32_t text = c->r[4];
    f_0289419C_orig(c);
    const uint32_t player = c->r[3];
    if (!player || !text) return;
    char name[32] = {};
    for (size_t i = 0; i + 1 < sizeof name && (name[i] = char(ld8(text + uint32_t(i)))); i++) {}
    const bool music = !strcmp(name, "PLAYER_SEQ_BGM") || !strcmp(name, "PLAYER_STRM_BGM") ||
                       !strcmp(name, "PLAYER_STRM_SUB_BGM");
    Sound known;
    if (audio::trace() && !audio::player_kind(player, known))
        LOG("[audio-mix] player %08X %s: %s", player, name, music ? "music" : "effects");
    audio::remember_player(player, music ? Sound::kMusic : Sound::kEffects);
}

// hdPlayerSetChannelVolume(player, channel, volume)
extern "C" void hook_0289765C(Cpu* c) {
    Sound kind;
    if (audio::player_kind(c->r[3], kind))
        if (const float factor = audio::volume(kind); factor != 1.0f) c->f[1].ps0 = to_single(c->f[1].ps0 * factor);
    f_0289765C_orig(c);
}
