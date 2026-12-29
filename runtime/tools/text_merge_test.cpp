// SPDX-License-Identifier: MPL-2.0
// text_merge (#740): a text mod's 2D pack merged per message over the base pack (the game's or a seed's), on
// synthetic message files and packs (text_merge_fixture.h).
#include "mods/text_merge.h"
#include "text_merge_fixture.h"

#include <cassert>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>

void log_msg(const char* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vfprintf(stderr, fmt, a);
    va_end(a);
    fputc('\n', stderr);
}

using text_fixture::Bytes;
using text_fixture::msbt;
namespace merge = mods::text_merge;
namespace fs = std::filesystem;

namespace {
// the installed game's message file, a seed's (one line changed, its own dungeon-item messages added), and a
// player model's dialogue mod made from the game's file (one line changed, one removed, one added)
const Bytes kGame = msbt({{"00102", "You got a Green Rupee!"}, {"00122", "You got a small key!"}, {"01000", "Hello, boy!", 5}});
const Bytes kSeed = msbt({{"00102", "You got a Green Rupee!"},
                          {"00122", "You got a small key!"},
                          {"01000", "Hello there, sailor!", 5},
                          {"00165", "You got a Dragon Roost Cavern Small Key!"},
                          {"00191", "You got the Dragon Roost Cavern Dungeon Map!"}});
const Bytes kMod = msbt({{"00102", "You got a Green Rupee!"}, {"01000", "Hello, girl!", 5}, {"02000", "A line of the mod's own"}});

std::map<std::string, std::string> texts_of(const Bytes& m) { return mods::msbt::texts(m); }

void merge_msbt_three_way() {
    merge::Report r;
    Bytes out;
    assert(merge::merge_msbt(kGame, kSeed, kMod, out, r));
    const auto pack = text_fixture::pack({{"message_msbt.szs", text_fixture::archive("message", out)}});
    const auto t = text_fixture::texts(pack, "message");  // every label in the bucket the game looks in
    assert(t.size() == 6);
    assert(t.at("01000") == "Hello, girl!");                          // the mod's changed line wins over the seed's
    assert(t.at("02000") == "A line of the mod's own");               // the mod's own message
    assert(t.at("00122") == "You got a small key!");                  // the mod removed it: the base's
    assert(t.at("00165") == "You got a Dragon Roost Cavern Small Key!");  // the seed's own messages stay (#740)
    assert(t.at("00191") == "You got the Dragon Roost Cavern Dungeon Map!");
    assert(t.at("00102") == "You got a Green Rupee!");
    assert(r.from_mod == 2 && r.from_base == 3 && r.files_merged == 1);
    assert(!r.notes.empty() && r.notes[0].find("00165") != std::string::npos);
    // attributes and the attribute pool stay with their messages: 01000's speaker is 5 (ATR1 entry 1 in the mod's order)
    const size_t atr = 0x20 + 16 + ((out[0x24] << 24 | out[0x25] << 16 | out[0x26] << 8 | out[0x27]) + 15) / 16 * 16;
    assert(!memcmp(&out[atr], "ATR1", 4));
    assert(out[atr + 16 + 8 + 23 * 1] == 5);
    assert(!memcmp(&out[atr + 16 + 8 + 23 * 6], "pool", 4));
    // the file's header: section count and size
    assert(out[0x0F] == 4 && (uint32_t(out[0x12]) << 24 | out[0x13] << 16 | out[0x14] << 8 | out[0x15]) == out.size());
}

void merge_msbt_seed_line_kept() {
    // the mod copies the game's 01000 unchanged: the seed's changed 01000 stays (the mod didn't mean to change it)
    const Bytes mod = msbt({{"00102", "You got a Green Rupee!"}, {"00122", "You got a TINY key!"}, {"01000", "Hello, boy!", 5}});
    merge::Report r;
    Bytes out;
    assert(merge::merge_msbt(kGame, kSeed, mod, out, r));
    const auto t = texts_of(out);
    assert(t.at("01000") == "Hello there, sailor!" && t.at("00122") == "You got a TINY key!" && t.count("00165"));
    // no installed game's file: every message of the mod counts as changed, the base's others are added
    merge::Report r2;
    assert(merge::merge_msbt({}, kSeed, mod, out, r2));
    const auto t2 = texts_of(out);
    assert(t2.at("01000") == "Hello, boy!" && t2.count("00165") && t2.count("00191"));
}

void merge_msbt_nothing_to_add() {
    // the mod has every message of the base: its file byte for byte
    const Bytes mod = msbt({{"00102", "You got a Green Rupee!"}, {"00122", "You got a TINY key!"}, {"01000", "Hello, girl!", 5}});
    merge::Report r;
    Bytes out;
    assert(merge::merge_msbt(kGame, kGame, mod, out, r) && out == mod && r.from_base == 0 && r.files_merged == 0);
    // files that can't be read: no merge
    Bytes bad = mod;
    bad[0x0C] = 0;  // not UTF-16
    assert(!merge::merge_msbt(kGame, kGame, bad, out, r));
    assert(!merge::merge_msbt(kGame, Bytes(10, 0), mod, out, r));
    Bytes cut(mod.begin(), mod.begin() + 0x60);  // truncated
    assert(!merge::merge_msbt(kGame, kGame, cut, out, r));
}

const Bytes kFont{'F', 'O', 'N', 'T', 1}, kModFont{'F', 'O', 'N', 'T', 2}, kLayout{'L', 'Y', 'T', 1}, kSeedLayout{'L', 'Y', 'T', 2};
const Bytes kMain = msbt({{"T_Main", "Start"}}), kSeedMain = msbt({{"T_Main", "Start the seed"}});

void merge_whole_pack() {
    const Bytes game = text_fixture::pack({{"message_msbt.szs", text_fixture::archive("message", kGame)},
                                           {"Main_00_msbt.szs", text_fixture::archive("Main_00", kMain)},
                                           {"CKingFont.bffnt", kFont},
                                           {"Title_00.szs", kLayout}});
    const Bytes seed = text_fixture::pack({{"message_msbt.szs", text_fixture::archive("message", kSeed)},
                                           {"Main_00_msbt.szs", text_fixture::archive("Main_00", kSeedMain)},
                                           {"CKingFont.bffnt", kFont},
                                           {"Title_00.szs", kSeedLayout}});
    // the mod: the game's pack with its message file changed and its font replaced
    const Bytes mod = text_fixture::pack({{"message_msbt.szs", text_fixture::archive("message", kMod)},
                                          {"Main_00_msbt.szs", text_fixture::archive("Main_00", kMain)},
                                          {"CKingFont.bffnt", kModFont},
                                          {"Title_00.szs", kLayout}});
    merge::Report r;
    const Bytes out = merge::merge_pack(game, seed, mod, r);
    const auto members = item_icons::read_sarc(out);
    assert(members.size() == 4);
    assert(members.at("CKingFont.bffnt") == kModFont);  // the mod's font
    assert(members.at("Title_00.szs") == kSeedLayout);  // the mod's copy of the game's layout: the seed's stays
    assert(text_fixture::texts(out, "Main_00").at("T_Main") == "Start the seed");  // likewise a whole message file
    const auto t = text_fixture::texts(out, "message");
    assert(t.at("01000") == "Hello, girl!" && t.at("00165") == "You got a Dragon Roost Cavern Small Key!" && t.count("00122"));
    assert(r.files_merged == 1 && r.members_mod == 1);
    // members aligned as the game's pack (0x2000)
    std::cerr << "merged pack: " << out.size() << " bytes, notes:";
    for (const auto& n : r.notes) std::cerr << " [" << n << "]";
    std::cerr << "\n";
    // the mod's pack over the game's own with every message: the mod's pack byte for byte
    const Bytes full = text_fixture::pack({{"message_msbt.szs", text_fixture::archive("message", kGame)},
                                           {"Main_00_msbt.szs", text_fixture::archive("Main_00", kMain)},
                                           {"CKingFont.bffnt", kModFont},
                                           {"Title_00.szs", kLayout}});
    merge::Report r2;
    assert(merge::merge_pack(game, game, full, r2) == full);
    // safety net: a message archive of the mod that can't be read is the base's (no message lost)
    const Bytes broken = text_fixture::pack({{"message_msbt.szs", Bytes{'Y', 'a', 'z', '0', 0, 0, 0, 9}},
                                             {"Main_00_msbt.szs", text_fixture::archive("Main_00", kMain)},
                                             {"CKingFont.bffnt", kModFont},
                                             {"Title_00.szs", kLayout}});
    merge::Report r3;
    const Bytes safe = merge::merge_pack(game, seed, broken, r3);
    assert(text_fixture::texts(safe, "message").count("00165"));
    assert(!r3.notes.empty() && r3.notes[0].find("can't be read") != std::string::npos);
    // a message file inside an archive that can't be read: likewise
    Bytes bad_msbt = kMod;
    bad_msbt[0x0E] = 0, bad_msbt[0x0F] = 9;  // nine sections
    const Bytes broken2 = text_fixture::pack({{"message_msbt.szs", text_fixture::archive("message", bad_msbt)},
                                              {"Main_00_msbt.szs", text_fixture::archive("Main_00", kMain)},
                                              {"CKingFont.bffnt", kModFont},
                                              {"Title_00.szs", kLayout}});
    merge::Report r4;
    assert(text_fixture::texts(merge::merge_pack(game, seed, broken2, r4), "message").count("00165"));
    // not a pack: an error (the port then reads the mod's file as it is)
    bool threw = false;
    try {
        merge::Report r5;
        merge::merge_pack(game, seed, Bytes{'n', 'o'}, r5);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    assert(threw);
}

void write(const fs::path& p, const Bytes& b) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}
Bytes read(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(f), {});
}

void port_cache() {
    const fs::path root = fs::temp_directory_path() /
        ("wwhd-text-merge-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const Bytes game = text_fixture::pack({{"message_msbt.szs", text_fixture::archive("message", kGame)}});
    const Bytes seed = text_fixture::pack({{"message_msbt.szs", text_fixture::archive("message", kSeed)}});
    const Bytes mod = text_fixture::pack({{"message_msbt.szs", text_fixture::archive("message", kMod)}});
    write(root / "game.pack", game), write(root / "seed.pack", seed), write(root / "mod.pack", mod);
    merge::set_cache_dir(root / "cache");
    const std::string served = merge::pack_for((root / "mod.pack").string(), (root / "seed.pack").string(), (root / "game.pack").string());
    assert(served != (root / "mod.pack").string() && fs::path(served).parent_path() == root / "cache");
    const auto t = text_fixture::texts(read(served), "message");
    assert(t.at("01000") == "Hello, girl!" && t.count("00165") && t.count("00191"));
    // asked again (the game reads the pack twice): the same file
    assert(merge::pack_for((root / "mod.pack").string(), (root / "seed.pack").string(), (root / "game.pack").string()) == served);
    // no base file, or a mod pack that is not a pack: the mod's file as it is
    assert(merge::pack_for((root / "mod.pack").string(), (root / "none.pack").string(), "") == (root / "mod.pack").string());
    write(root / "junk.pack", Bytes{'j', 'u', 'n', 'k'});
    assert(merge::pack_for((root / "junk.pack").string(), (root / "seed.pack").string(), "") == (root / "junk.pack").string());
    // a mod with every message of the base: its own file
    write(root / "full.pack", game);
    assert(merge::pack_for((root / "full.pack").string(), (root / "game.pack").string(), (root / "game.pack").string()) ==
           (root / "full.pack").string());
    // the cache keeps the newest four packs and the ones served this session; older ones go
    const auto old = fs::file_time_type::clock::now() - std::chrono::hours(24);
    for (int i = 0; i < 6; i++) {
        const fs::path p = root / "cache" / ("text-merge-old" + std::to_string(i) + ".pack");
        write(p, Bytes{1});
        fs::last_write_time(p, old - std::chrono::hours(i));
    }
    fs::last_write_time(served, old - std::chrono::hours(48));  // served this session, but the oldest
    write(root / "mod2.pack", text_fixture::pack({{"message_msbt.szs", text_fixture::archive("message", msbt({{"01000", "Hi"}}))}}));
    const std::string served2 =
        merge::pack_for((root / "mod2.pack").string(), (root / "seed.pack").string(), (root / "game.pack").string());
    assert(served2 != (root / "mod2.pack").string() && fs::exists(served2) && fs::exists(served));
    size_t kept = 0;
    for (const auto& e : fs::directory_iterator(root / "cache")) kept += e.path().filename().string().rfind("text-merge-", 0) == 0;
    // the four newest (the new pack, the full pack's marker, old0, old1) and the first pack (served this session)
    assert(kept == 5);
    assert(fs::exists(root / "cache" / "text-merge-old1.pack") && !fs::exists(root / "cache" / "text-merge-old2.pack"));
    fs::remove_all(root);
}
}  // namespace

int main() {
    merge_msbt_three_way();
    merge_msbt_seed_line_kept();
    merge_msbt_nothing_to_add();
    merge_whole_pack();
    port_cache();
    std::cout << "text_merge: per-message merge, safety net and cache passed\n";
}
