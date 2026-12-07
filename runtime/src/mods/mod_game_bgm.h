// SPDX-License-Identifier: MPL-2.0
// The game's own music tracks a scene's music step can start by name ("bgm"), as the game's events do (d_event_data's
// BGM_START, and its actors' mDoAud_bgmStart calls): the names are the decomp's JA_BGM_* ids without the prefix.
#pragma once
#include <cstdint>
#include <string>

namespace mod_game_bgm {

struct Track {
    const char* name;
    uint32_t id;
};

inline constexpr Track kTracks[] = {
    {"ISLAND_LINK", 0x80000001u},
    {"ITEM_GET", 0x80000002u},
    {"GOMA", 0x80000003u},
    {"BATTLE_NORM", 0x80000004u},
    {"KINDAN_BOSS", 0x80000005u},
    {"D_RYU_MT", 0x80000006u},
    {"I_MAJU", 0x80000007u},
    {"OPEN_BOX", 0x80000009u},
    {"DIE_LINK", 0x8000000Au},
    {"SEA_GAME", 0x8000000Bu},
    {"ISLAND_LINK_2", 0x8000000Eu},
    {"I_MAJU_JAIL", 0x8000000Fu},
    {"GOMA_2", 0x80000010u},
    {"JI_TRAINING", 0x80000011u},
    {"TETRA_MEET", 0x80000012u},
    {"BK_FLY_DOWN", 0x80000013u},
    {"DK_BATTLE", 0x80000014u},
    {"MJ_TOWER_BATTLE", 0x80000015u},
    {"FIND_TETRA", 0x80000016u},
    {"I_LINK_FOREST", 0x80000017u},
    {"HOUSE_G", 0x80000018u},
    {"MBOSS", 0x80000019u},
    {"MBOSS_S", 0x8000001Au},
    {"SEA_ENEMY", 0x8000001Cu},
    {"MORNING", 0x8000001Du},
    {"SELECT", 0x8000001Eu},
    {"TAKT_MAKORE", 0x80000021u},
    {"TAKT_MEDRI", 0x80000022u},
    {"BST_BATTLE", 0x80000023u},
    {"GET_HEART", 0x80000024u},
    {"ITEM_GET_S", 0x80000025u},
    {"GET_SONG", 0x80000027u},
    {"KAMI_TOWER", 0x80000028u},
    {"RANE_BATTLE", 0x80000029u},
    {"DIOCTA_BATTLE", 0x8000002Bu},
    {"D_EARTH", 0x8000002Du},
    {"SEA", 0x8000002Eu},
    {"D_WIND", 0x8000002Fu},
    {"TAKT_CHUYA", 0x80000030u},
    {"TAKT_KAZE", 0x80000031u},
    {"TAKT_SHIPPU", 0x80000032u},
    {"HYRULE_OFF", 0x80000034u},
    {"CB_NEXTYEAR", 0x80000036u},
    {"CB_NEXTYEAR_W", 0x80000037u},
    {"ISLAND_LINK_0", 0x80000038u},
    {"ISLAND_WOOD", 0x80000039u},
    {"ISLAND_DRAGON", 0x8000003Au},
    {"SEA_STORM", 0x8000003Cu},
    {"PIRATE_DEMO5", 0x8000003Du},
    {"I_WOOD_INNER", 0x8000003Fu},
    {"P_GANON_1", 0x80000041u},
    {"D_GANON_1", 0x80000042u},
    {"D_GANON_2", 0x80000043u},
    {"BAACHAN", 0x80000044u},
    {"DEKU_PINCH", 0x80000045u},
    {"DIOCTA_2", 0x80000046u},
    {"P_GANON_2", 0x80000047u},
    {"BIG_POW", 0x80000048u},
    {"PAST_BIG_POW", 0x80000049u},
    {"PAST_BKM", 0x8000004Au},
    {"PAST_RANE", 0x8000004Cu},
    {"GET_PEARL", 0x8000004Fu},
    {"BIRDMAN_GOAL", 0x80000051u},
    {"BIRDMAN_FAIL", 0x80000052u},
    {"ELF", 0x80000053u},
    {"ISLAND_LINK_3", 0x80000055u},
    {"JABOO_CAVE", 0x80000057u},
    {"BGN_KUGUTSU", 0x80000059u},
    {"BGN_TARABA", 0x8000005Au},
    {"BGN_HAYAMUSHI", 0x8000005Bu},
    {"BGN_TARABA_IN", 0x8000005Cu},
    {"BGN_GET_BOX", 0x8000005Du},
    {"MAKORE_TAKT_8", 0x8000005Fu},
    {"MEDORI_TAKT_8", 0x80000060u},
    {"TRIFORCE_DEMO", 0x80000061u},
};

// The track's id by name (case as listed), 0 when the game has none of that name
inline uint32_t find(const std::string& name) {
    for (const auto& t : kTracks)
        if (name == t.name) return t.id;
    return 0;
}

}  // namespace mod_game_bgm
