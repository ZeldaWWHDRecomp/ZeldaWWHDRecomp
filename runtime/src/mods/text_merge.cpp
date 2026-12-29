// SPDX-License-Identifier: MPL-2.0
// Text mods merged per message (issue #740); see text_merge.h.
#include "text_merge.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <set>
#include <stdexcept>

#include "item_icons.h"
#include "runtime.h"

namespace mods::text_merge {
namespace {

uint32_t be16(const Bytes& b, size_t o) { return o + 2 <= b.size() ? uint32_t(b[o]) << 8 | b[o + 1] : 0; }
uint32_t be32(const Bytes& b, size_t o) {
    return o + 4 <= b.size() ? uint32_t(b[o]) << 24 | uint32_t(b[o + 1]) << 16 | uint32_t(b[o + 2]) << 8 | b[o + 3] : 0;
}
void put16(Bytes& b, uint32_t v) { b.push_back(uint8_t(v >> 8)), b.push_back(uint8_t(v)); }
void put32(Bytes& b, uint32_t v) { put16(b, v >> 16), put16(b, v); }
void set32(Bytes& b, size_t o, uint32_t v) {
    b[o] = uint8_t(v >> 24), b[o + 1] = uint8_t(v >> 16), b[o + 2] = uint8_t(v >> 8), b[o + 3] = uint8_t(v);
}

// ---- MSBT (LibMessageStudio "MsgStdBn", big endian, UTF-16): LBL1 labels, ATR1 attributes, TSY1 styles, TXT2
struct Message {
    std::string label;
    Bytes atr, tsy, text;  // the entry's attribute bytes, style bytes and text (UTF-16 with its terminator)
    bool operator==(const Message& o) const { return atr == o.atr && tsy == o.tsy && text == o.text; }
};
struct Msbt {
    Bytes header;                    // the first 0x20 bytes
    std::vector<std::string> order;  // the sections, in file order
    uint32_t buckets = 0, atr_size = 0;
    Bytes atr_pool;                  // ATR1 bytes after the entries (kept as they are)
    std::vector<Message> messages;   // by label index
    std::map<std::string, size_t> by_label;
};

bool parse(const Bytes& m, Msbt& out) {
    const size_t n = m.size();
    if (n < 0x20 || memcmp(m.data(), "MsgStdBn", 8) || m[8] != 0xFE || m[9] != 0xFF || m[0x0C] != 1) return false;
    out.header.assign(m.begin(), m.begin() + 0x20);
    size_t lbl = 0, lbl_size = 0, atr = 0, atr_size = 0, tsy = 0, tsy_size = 0, txt = 0, txt_size = 0;
    uint32_t sections = be16(m, 0x0E);
    size_t p = 0x20;
    for (; sections; sections--) {
        if (p + 16 > n) return false;
        const size_t size = be32(m, p + 4);
        if (size > n - p - 16) return false;
        const std::string magic(reinterpret_cast<const char*>(&m[p]), 4);
        if (magic == "LBL1") lbl = p + 16, lbl_size = size;
        else if (magic == "ATR1") atr = p + 16, atr_size = size;
        else if (magic == "TSY1") tsy = p + 16, tsy_size = size;
        else if (magic == "TXT2") txt = p + 16, txt_size = size;
        else return false;  // a section this merge doesn't know: not merged
        for (const auto& s : out.order)
            if (s == magic) return false;
        out.order.push_back(magic);
        p = (p + 16 + size + 15) & ~size_t(15);
    }
    if (!lbl || !txt || lbl_size < 4 || txt_size < 4) return false;
    const uint32_t count = be32(m, txt);
    if (count > (txt_size - 4) / 4) return false;
    out.messages.assign(count, {});
    out.buckets = be32(m, lbl);
    if (!out.buckets || 4 + size_t(out.buckets) * 8 > lbl_size) return false;
    for (uint32_t b = 0; b < out.buckets; b++) {
        const uint32_t k = be32(m, lbl + 4 + b * 8);
        size_t q = be32(m, lbl + 8 + b * 8);
        for (uint32_t i = 0; i < k; i++) {
            if (q >= lbl_size) return false;
            const size_t len = m[lbl + q];
            if (!len || q + 1 + len + 4 > lbl_size) return false;
            const uint32_t index = be32(m, lbl + q + 1 + len);
            if (index >= count || !out.messages[index].label.empty()) return false;
            out.messages[index].label.assign(reinterpret_cast<const char*>(&m[lbl + q + 1]), len);
            q += 1 + len + 4;
        }
    }
    for (uint32_t i = 0; i < count; i++) {
        Message& msg = out.messages[i];
        if (msg.label.empty() || !out.by_label.emplace(msg.label, i).second) return false;  // every entry has one label
        const size_t a = be32(m, txt + 4 + i * 4), e = i + 1 < count ? be32(m, txt + 8 + i * 4) : txt_size;
        if (a < 4 + size_t(count) * 4 || a > e || e > txt_size) return false;
        msg.text.assign(m.begin() + txt + a, m.begin() + txt + e);
    }
    if (atr) {
        if (atr_size < 8 || be32(m, atr) != count) return false;
        out.atr_size = be32(m, atr + 4);
        if (out.atr_size > 256 || 8 + size_t(count) * out.atr_size > atr_size) return false;
        for (uint32_t i = 0; i < count; i++) {
            const size_t at = atr + 8 + size_t(i) * out.atr_size;
            out.messages[i].atr.assign(m.begin() + at, m.begin() + at + out.atr_size);
        }
        const size_t end = atr + 8 + size_t(count) * out.atr_size;
        out.atr_pool.assign(m.begin() + end, m.begin() + atr + atr_size);
    }
    if (tsy) {
        if (tsy_size != size_t(count) * 4) return false;
        for (uint32_t i = 0; i < count; i++) out.messages[i].tsy.assign(m.begin() + tsy + i * 4, m.begin() + tsy + i * 4 + 4);
    }
    return true;
}

// LibMessageStudio's label hash (the game looks a label up in its bucket)
uint32_t label_hash(const std::string& s, uint32_t buckets) {
    uint32_t h = 0;
    for (unsigned char c : s) h = h * 0x492 + c;
    return h % buckets;
}

void section(Bytes& out, const char* magic, const Bytes& body) {
    out.insert(out.end(), magic, magic + 4);
    put32(out, uint32_t(body.size()));
    out.resize(out.size() + 8, 0);
    out.insert(out.end(), body.begin(), body.end());
    while (out.size() % 16) out.push_back(0xAB);
}

// `like`'s layout (header, sections, buckets, attribute size) with these messages
Bytes write(const Msbt& like, const std::vector<Message>& messages) {
    const uint32_t count = uint32_t(messages.size());
    Bytes out = like.header;
    for (const std::string& magic : like.order) {
        Bytes body;
        if (magic == "LBL1") {
            std::vector<std::vector<uint32_t>> buckets(like.buckets);
            for (uint32_t i = 0; i < count; i++) buckets[label_hash(messages[i].label, like.buckets)].push_back(i);
            put32(body, like.buckets);
            uint32_t at = 4 + like.buckets * 8;
            for (const auto& b : buckets) {
                put32(body, uint32_t(b.size())), put32(body, at);
                for (uint32_t i : b) at += 1 + uint32_t(messages[i].label.size()) + 4;
            }
            for (const auto& b : buckets)
                for (uint32_t i : b) {
                    body.push_back(uint8_t(messages[i].label.size()));
                    body.insert(body.end(), messages[i].label.begin(), messages[i].label.end());
                    put32(body, i);
                }
        } else if (magic == "ATR1") {
            put32(body, count), put32(body, like.atr_size);
            for (const Message& msg : messages) {
                Bytes a = msg.atr;
                a.resize(like.atr_size, 0);
                body.insert(body.end(), a.begin(), a.end());
            }
            body.insert(body.end(), like.atr_pool.begin(), like.atr_pool.end());
        } else if (magic == "TSY1") {
            for (const Message& msg : messages) {
                Bytes t = msg.tsy;
                t.resize(4, 0);
                body.insert(body.end(), t.begin(), t.end());
            }
        } else if (magic == "TXT2") {
            put32(body, count);
            uint32_t at = 4 + count * 4;
            for (const Message& msg : messages) put32(body, at), at += uint32_t(msg.text.size());
            for (const Message& msg : messages) body.insert(body.end(), msg.text.begin(), msg.text.end());
        }
        section(out, magic.c_str(), body);
    }
    out[0x0E] = uint8_t(like.order.size() >> 8), out[0x0F] = uint8_t(like.order.size());
    set32(out, 0x12, uint32_t(out.size()));
    return out;
}

// a message as the mod's layout stores it (attribute and style sizes), for comparing and writing
Message as_in(const Msbt& like, Message msg) {
    if (std::find(like.order.begin(), like.order.end(), "ATR1") != like.order.end()) msg.atr.resize(like.atr_size, 0);
    else msg.atr.clear();
    if (std::find(like.order.begin(), like.order.end(), "TSY1") != like.order.end()) msg.tsy.resize(4, 0);
    else msg.tsy.clear();
    return msg;
}

void note(Report& r, const std::string& text) {
    if (r.notes.size() < 64) r.notes.push_back(text);
}

bool ends_with(const std::string& s, const char* suffix) {
    const size_t n = strlen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}
bool has_msbt(const std::map<std::string, Bytes>& files) {
    for (const auto& [name, _] : files)
        if (ends_with(name, ".msbt")) return true;
    return false;
}
// a member that is an archive of message files: its files, or false
bool message_archive(const std::string& name, const Bytes& data, std::map<std::string, Bytes>& files) {
    if (!ends_with(name, ".szs")) return false;
    try {
        files = item_icons::read_sarc(item_icons::yaz0_decode(data));
    } catch (const std::exception&) {
        return false;
    }
    return has_msbt(files);
}

}  // namespace

bool merge_msbt(const Bytes& original, const Bytes& base, const Bytes& mod, Bytes& out, Report& report) {
    Msbt o, b, m;
    if (!parse(base, b) || !parse(mod, m)) return false;
    const bool have_original = !original.empty() && parse(original, o);
    std::vector<Message> result;
    result.reserve(m.messages.size() + b.messages.size());
    size_t from_base = 0, from_mod = 0;
    std::string kept;
    auto keep = [&](const std::string& label) {
        if (++from_base <= 12) kept += (kept.empty() ? "" : ", ") + label;
    };
    for (const Message& msg : m.messages) {
        const auto in_base = b.by_label.find(msg.label);
        const Message* base_msg = in_base == b.by_label.end() ? nullptr : &b.messages[in_base->second];
        bool changed = true;  // by the mod, against the installed game's message
        if (have_original)
            if (const auto it = o.by_label.find(msg.label); it != o.by_label.end()) changed = !(as_in(m, o.messages[it->second]) == msg);
        if (changed || !base_msg) {
            result.push_back(msg);
            if (!base_msg || !(as_in(m, *base_msg) == msg)) from_mod++;
            continue;
        }
        Message chosen = as_in(m, *base_msg);  // the mod has the game's own line: the base's line stays
        if (!(chosen == msg)) keep(msg.label);
        chosen.label = msg.label;
        result.push_back(std::move(chosen));
    }
    for (const Message& msg : b.messages)
        if (!m.by_label.count(msg.label)) {
            keep(msg.label);
            result.push_back(as_in(m, msg));
        }
    report.from_mod += from_mod;
    report.from_base += from_base;
    if (!from_base) {
        out = mod;  // nothing of the base is missing: the mod's file as it is
        return true;
    }
    if (from_base > 12) kept += ", ...";
    note(report, std::to_string(from_base) + " from the base (" + kept + ")");
    out = write(m, result);
    report.files_merged++;
    return true;
}

Bytes merge_pack(const Bytes& original, const Bytes& base, const Bytes& mod, Report& report) {
    using Files = std::map<std::string, Bytes>;
    const Files m = item_icons::read_sarc(mod), b = item_icons::read_sarc(base);
    Files o;
    try {
        if (!original.empty()) o = item_icons::read_sarc(original);
    } catch (const std::exception&) {
        o.clear();  // no usable original: every member of the mod counts as changed
    }
    Files result = b;
    bool differs = false;  // the result is not the mod's pack
    for (const auto& [name, data] : b)
        if (!m.count(name)) differs = true;  // a member only the base has
    for (const auto& [name, data] : m) {
        const auto in_base = b.find(name);
        if (in_base == b.end()) {
            result[name] = data;  // a member only the mod has
            continue;
        }
        if (in_base->second == data) continue;
        const auto in_original = o.find(name);
        if (in_original != o.end() && in_original->second == data) {
            differs = true;  // the mod's copy of the game's member: the base's stays
            continue;
        }
        Files mf, bf, of;
        const bool mod_messages = message_archive(name, data, mf);
        if (!mod_messages || !message_archive(name, in_base->second, bf)) {
            if (!mod_messages && ends_with(name, "_msbt.szs") && message_archive(name, in_base->second, bf)) {
                // safety net: a message archive of the mod that can't be read loses no message of the base
                note(report, name + ": the mod's copy can't be read; the base's is used");
                differs = true;
                continue;
            }
            result[name] = data;  // fonts, layouts: the mod's
            report.members_mod++;
            continue;
        }
        if (in_original != o.end()) message_archive(name, in_original->second, of);
        Files merged = bf;
        bool inner_differs = false;
        for (const auto& [file, _] : bf)
            if (!mf.count(file)) inner_differs = true;
        for (const auto& [file, fdata] : mf) {
            const auto bi = bf.find(file);
            if (bi == bf.end() || bi->second == fdata) {
                merged[file] = fdata;
                continue;
            }
            const auto oi = of.find(file);
            if (ends_with(file, ".msbt")) {
                Bytes out;
                Report part;
                if (merge_msbt(oi == of.end() ? Bytes{} : oi->second, bi->second, fdata, out, part)) {
                    for (const std::string& n : part.notes) note(report, name + "/" + file + ": " + n);
                    report.from_mod += part.from_mod, report.from_base += part.from_base, report.files_merged += part.files_merged;
                    if (out != fdata) inner_differs = true;
                    merged[file] = std::move(out);
                } else {
                    // safety net: a message file of the mod that can't be read is the base's
                    note(report, name + "/" + file + ": the mod's file can't be read; the base's is used");
                    inner_differs = true;
                }
                continue;
            }
            if (oi != of.end() && oi->second == fdata) inner_differs = true;  // the game's file: the base's stays
            else merged[file] = fdata;
        }
        if (!inner_differs) {
            result[name] = data;
            continue;
        }
        result[name] = item_icons::yaz0_compress(item_icons::pack_archive(merged));
        differs = true;
    }
    if (!differs) return mod;
    return item_icons::pack_archive(result);
}

// ---------------------------------------------------------------- the port
namespace {
std::mutex g_mu;
std::filesystem::path g_cache;
std::map<std::string, std::string> g_served;  // mod|base|original -> the path served
constexpr uint32_t kVersion = 1;              // of the merge: a change builds the packs again

bool read_file(const std::string& path, Bytes& out) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || size > (256ull << 20)) return false;
    std::ifstream f(path, std::ios::binary);
    out.resize(size_t(size));
    return f.read(reinterpret_cast<char*>(out.data()), std::streamsize(size)) || size == 0;
}
uint64_t fnv(uint64_t h, const void* p, size_t n) {
    const auto* b = static_cast<const uint8_t*>(p);
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 0x100000001B3ull;
    return h;
}
std::string file_name(const std::string& path) { return std::filesystem::path(path).filename().string(); }
// The cache keeps the newest kKeep merged packs (each seed or mod update makes a new one, about 12 MB); older ones
// and the ones this session doesn't read go. The packs served this session always stay.
constexpr size_t kKeep = 4;
void prune(const std::filesystem::path& dir) {
    std::error_code ec;
    std::vector<std::pair<std::filesystem::file_time_type, std::filesystem::path>> packs;
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        if (name.rfind("text-merge-", 0) != 0 || ends_with(name, ".tmp")) continue;
        packs.emplace_back(it->last_write_time(ec), it->path());
    }
    std::sort(packs.begin(), packs.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::set<std::string> served;
    for (const auto& [_, path] : g_served) served.insert(path);
    for (size_t i = kKeep; i < packs.size(); i++)
        if (!served.count(packs[i].second.string())) std::filesystem::remove(packs[i].second, ec);
}
}  // namespace

void set_cache_dir(const std::filesystem::path& dir) {
    std::lock_guard lock(g_mu);
    g_cache = dir;
}

std::string pack_for(const std::string& mod_pack, const std::string& base, const std::string& original) {
    std::error_code ec;
    if (base.empty() || !std::filesystem::is_regular_file(base, ec) || base == mod_pack) return mod_pack;
    // test aid: WWHD_TEXT_MERGE=0 reads the mod's pack as it is (the behaviour before #740's merge)
    static const bool off = [] { const char* e = getenv("WWHD_TEXT_MERGE"); return e && std::string(e) == "0"; }();
    if (off) return mod_pack;
    std::lock_guard lock(g_mu);
    const std::string key = mod_pack + "|" + base + "|" + original;
    if (const auto it = g_served.find(key); it != g_served.end()) return it->second;
    std::string& served = g_served[key];
    served = mod_pack;
    try {
        Bytes m, b, o;
        if (!read_file(mod_pack, m)) throw std::runtime_error("can't read the mod's pack");
        if (!read_file(base, b)) throw std::runtime_error("can't read " + base);
        if (!original.empty() && original != base && std::filesystem::is_regular_file(original, ec) && !read_file(original, o))
            o.clear();
        if (original == base) o = b;
        uint64_t h = fnv(0xCBF29CE484222325ull, &kVersion, sizeof kVersion);
        for (const Bytes* part : {&m, &b, &o}) {
            const uint64_t n = part->size();
            h = fnv(fnv(h, &n, sizeof n), part->data(), part->size());
        }
        char name[64];
        snprintf(name, sizeof name, "text-merge-%016llx.pack", (unsigned long long)h);
        const std::filesystem::path dir = g_cache.empty() ? std::filesystem::temp_directory_path() / "wwhd-text-merge" : g_cache;
        const std::filesystem::path out = dir / name, same = dir / (std::string(name) + ".same");
        if (std::filesystem::exists(same, ec)) {  // built before: nothing to add to the mod's pack
            std::filesystem::last_write_time(same, std::filesystem::file_time_type::clock::now(), ec);  // (kept by prune)
            return served;
        }
        if (std::filesystem::exists(out, ec)) {
            std::filesystem::last_write_time(out, std::filesystem::file_time_type::clock::now(), ec);
            LOG("[text] %s: the content mod's text merged per message over %s (cached %s)", file_name(mod_pack).c_str(),
                base.c_str(), out.filename().string().c_str());
            return served = out.string();
        }
        Report r;
        const Bytes merged = merge_pack(o, b, m, r);
        std::filesystem::create_directories(dir, ec);
        const bool unchanged = merged.size() == m.size() && merged == m;
        const std::filesystem::path target = unchanged ? same : out, tmp = target.string() + ".tmp";
        {
            std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
            if (!unchanged) f.write(reinterpret_cast<const char*>(merged.data()), std::streamsize(merged.size()));
            if (!f) throw std::runtime_error("can't write " + tmp.string());
        }
        std::filesystem::rename(tmp, target, ec);
        if (ec) throw std::runtime_error("can't write " + target.string() + " (" + ec.message() + ")");
        if (!unchanged) served = out.string();
        prune(dir);
        LOG("[text] %s: the content mod's text merged per message over %s: %zu messages of the mod, %zu kept from the base "
            "in %zu message files, %zu other members of the mod%s",
            file_name(mod_pack).c_str(), base.c_str(), r.from_mod, r.from_base, r.files_merged, r.members_mod,
            unchanged ? " (nothing to add: the mod's pack as it is)" : "");
        for (const std::string& n : r.notes) LOG("[text]   %s", n.c_str());
    } catch (const std::exception& e) {
        LOG("[text] %s: can't merge the content mod's text with %s (%s); the mod's pack is read as it is",
            file_name(mod_pack).c_str(), base.c_str(), e.what());
    }
    return served;
}

}  // namespace mods::text_merge
