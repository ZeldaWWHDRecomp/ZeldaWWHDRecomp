// SPDX-License-Identifier: MPL-2.0
// Synthetic message files (MSBT) and 2D packs for text_merge_test and mod_content_fs_test (#740): built here, no
// game file. A pack is a SARC whose message archives (<name>_msbt.szs) are Yaz0 SARCs holding <name>.msbt.
#pragma once
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "mods/item_icons.h"
#include "mods/msbt_text.h"

namespace text_fixture {
using Bytes = std::vector<uint8_t>;
struct Entry {
    std::string label, text;
    uint8_t attribute = 0;  // the first attribute byte (the speaker)
};
inline void be16(Bytes& b, uint32_t v) { b.push_back(uint8_t(v >> 8)), b.push_back(uint8_t(v)); }
inline void be32(Bytes& b, uint32_t v) { be16(b, v >> 16), be16(b, v); }
inline uint32_t hash(const std::string& s, uint32_t buckets) {
    uint32_t h = 0;
    for (unsigned char c : s) h = h * 0x492 + c;
    return h % buckets;
}
inline void section(Bytes& out, const char* magic, const Bytes& body) {
    out.insert(out.end(), magic, magic + 4);
    be32(out, uint32_t(body.size()));
    out.resize(out.size() + 8, 0);
    out.insert(out.end(), body.begin(), body.end());
    while (out.size() % 16) out.push_back(0xAB);
}
// A message file as the game's: LBL1 (7 buckets by the label hash), ATR1 (23-byte entries and a 4-byte pool),
// TSY1, TXT2 (UTF-16BE; a colour code before each text, as the game's item messages have)
inline Bytes msbt(const std::vector<Entry>& entries) {
    constexpr uint32_t kBuckets = 7, kAtr = 23;
    const uint32_t n = uint32_t(entries.size());
    std::vector<std::vector<uint32_t>> buckets(kBuckets);
    for (uint32_t i = 0; i < n; i++) buckets[hash(entries[i].label, kBuckets)].push_back(i);
    Bytes lbl;
    be32(lbl, kBuckets);
    uint32_t at = 4 + kBuckets * 8;
    for (const auto& b : buckets) {
        be32(lbl, uint32_t(b.size())), be32(lbl, at);
        for (uint32_t i : b) at += 1 + uint32_t(entries[i].label.size()) + 4;
    }
    for (const auto& b : buckets)
        for (uint32_t i : b) {
            lbl.push_back(uint8_t(entries[i].label.size()));
            lbl.insert(lbl.end(), entries[i].label.begin(), entries[i].label.end());
            be32(lbl, i);
        }
    Bytes atr;
    be32(atr, n), be32(atr, kAtr);
    for (const Entry& e : entries) {
        atr.push_back(e.attribute);
        atr.resize(atr.size() + kAtr - 1, 0);
    }
    atr.insert(atr.end(), {'p', 'o', 'o', 'l'});
    Bytes tsy;
    for (uint32_t i = 0; i < n; i++) be32(tsy, i % 3);
    std::vector<Bytes> texts;
    for (const Entry& e : entries) {
        Bytes t;
        for (uint16_t c : {0x0E, 0, 3, 2, 0xFFFF}) be16(t, c);  // a colour code
        for (unsigned char c : e.text) be16(t, c);
        be16(t, 0);
        texts.push_back(t);
    }
    Bytes txt;
    be32(txt, n);
    uint32_t off = 4 + 4 * n;
    for (const Bytes& t : texts) be32(txt, off), off += uint32_t(t.size());
    for (const Bytes& t : texts) txt.insert(txt.end(), t.begin(), t.end());
    Bytes m(0x20, 0);
    memcpy(m.data(), "MsgStdBn", 8);
    m[8] = 0xFE, m[9] = 0xFF, m[0x0C] = 1, m[0x0D] = 3, m[0x0F] = 4;
    section(m, "LBL1", lbl);
    section(m, "ATR1", atr);
    section(m, "TSY1", tsy);
    section(m, "TXT2", txt);
    const uint32_t size = uint32_t(m.size());
    m[0x12] = uint8_t(size >> 24), m[0x13] = uint8_t(size >> 16), m[0x14] = uint8_t(size >> 8), m[0x15] = uint8_t(size);
    return m;
}
// a message archive member (<name>_msbt.szs) holding <name>.msbt
inline Bytes archive(const std::string& name, const Bytes& m) {
    return item_icons::yaz0_compress(item_icons::pack_archive({{name + ".msbt", m}}));
}
inline Bytes pack(const std::map<std::string, Bytes>& members) { return item_icons::pack_archive(members); }
// the texts of <name>.msbt in a pack, as the game would find them: label -> text, each label looked up in the
// bucket its hash names (a label in the wrong bucket is not found)
inline std::map<std::string, std::string> texts(const Bytes& pack, const std::string& name) {
    const auto members = item_icons::read_sarc(pack);
    const auto it = members.find(name + "_msbt.szs");
    if (it == members.end()) return {};
    const Bytes m = item_icons::read_sarc(item_icons::yaz0_decode(it->second)).at(name + ".msbt");
    auto all = mods::msbt::texts(m);
    // the bucket check: LBL1 is the first section
    auto u32 = [&](size_t o) { return uint32_t(m[o]) << 24 | uint32_t(m[o + 1]) << 16 | uint32_t(m[o + 2]) << 8 | m[o + 3]; };
    const size_t lbl = 0x30;
    const uint32_t buckets = u32(lbl);
    std::map<std::string, std::string> found;
    for (const auto& [label, text] : all) {
        const uint32_t b = hash(label, buckets), k = u32(lbl + 4 + b * 8);
        size_t q = u32(lbl + 8 + b * 8);
        for (uint32_t i = 0; i < k; i++) {
            const size_t len = m[lbl + q];
            if (std::string(reinterpret_cast<const char*>(&m[lbl + q + 1]), len) == label) found[label] = text;
            q += 1 + len + 4;
        }
    }
    return found;
}
}  // namespace text_fixture
