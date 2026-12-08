// SPDX-License-Identifier: MPL-2.0
#include "marks.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>

namespace editor::marks {
namespace fs = std::filesystem;
namespace {

std::mutex g_file_mu;  // one change of a marks file at a time
std::mutex g_added_mu;
std::condition_variable g_added_cv;
uint64_t g_added = 0;

bool write_file(const fs::path& path, const std::string& data, std::string& why) {
    const fs::path tmp = path.string() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out || !out.write(data.data(), std::streamsize(data.size())) || !out.flush()) return why = "cannot write " + tmp.string(), false;
    }
    std::error_code ec;
    fs::rename(tmp, path, ec);
    if (ec) return fs::remove(tmp, ec), why = "cannot write " + path.string(), false;
    return true;
}

bool load(const std::string& dir, Value& out, std::string& why) {
    out = Value();
    out["format"] = 1;
    out["next"] = 1;
    out["marks"].type = Value::Array;
    const fs::path file = fs::path(dir) / "marks.json";
    std::error_code ec;
    if (!fs::exists(file, ec)) return true;
    std::ifstream in(file, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    Value v;
    try {
        v = mods::json::parse(s.str());
    } catch (const std::exception& e) {
        return why = file.string() + ": " + e.what(), false;
    }
    if (v.get("format").number != 1 || v.get("marks").type != Value::Array || v.get("next").type != Value::Number)
        return why = file.string() + " is not a marks file (format 1)", false;
    out = v;
    return true;
}

}  // namespace

bool read(const std::string& dir, Value& out, std::string& why) {
    std::lock_guard<std::mutex> lk(g_file_mu);
    return load(dir, out, why);
}

const Value* find(const Value& list, int id) {
    for (const Value& m : list.get("marks").array)
        if (m.get("id").type == Value::Number && int(m.get("id").number) == id) return &m;
    return nullptr;
}

std::string clean_note(const std::string& note) {
    std::string s;
    for (char c : note) s += c == '\n' || c == '\r' || c == '\t' ? ' ' : c;
    const size_t a = s.find_first_not_of(' '), b = s.find_last_not_of(' ');
    s = a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    if (s.size() > kMaxNote) {
        size_t cut = kMaxNote;
        while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80) --cut;  // not inside a character
        s.resize(cut);
    }
    return s;
}

std::string now_utc() {
    const std::time_t t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char b[32];
    std::strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%SZ", &tm);
    return b;
}

bool add(const std::string& dir, Value mark, const std::string& png, const std::string& time, Value& stored, std::string& why) {
    {
        std::lock_guard<std::mutex> lk(g_file_mu);
        Value list;
        if (!load(dir, list, why)) return false;
        if (int(list.get("marks").array.size()) >= kMaxMarks) return why = "this mod has " + std::to_string(kMaxMarks) + " marks: resolve or delete some (" + dir + ")", false;
        std::error_code ec;
        fs::create_directories(dir, ec);
        if (ec) return why = "cannot make " + dir, false;
        const int id = int(list.get("next").number);
        mark["id"] = id;
        mark["time"] = time;
        mark["note"] = clean_note(mark.get("note").string());
        mark.object.erase("picture");
        mark.object.erase("resolved");
        if (!png.empty()) {
            const std::string name = "mark-" + std::to_string(id) + ".png";
            if (!write_file(fs::path(dir) / name, png, why)) return false;
            mark["picture"] = name;
        }
        list["marks"].array.push_back(mark);
        list["next"] = id + 1;
        if (!write_file(fs::path(dir) / "marks.json", mods::json::dump(list), why)) return false;
        stored = mark;
    }
    {
        std::lock_guard<std::mutex> lk(g_added_mu);
        ++g_added;
    }
    g_added_cv.notify_all();
    return true;
}

bool resolve(const std::string& dir, int id, const std::string& note, const std::string& time, Value& stored, std::string& why) {
    std::lock_guard<std::mutex> lk(g_file_mu);
    Value list;
    if (!load(dir, list, why)) return false;
    for (Value& m : list["marks"].array) {
        if (m.get("id").type != Value::Number || int(m.get("id").number) != id) continue;
        m["resolved"]["note"] = clean_note(note);
        m["resolved"]["time"] = time;
        if (!write_file(fs::path(dir) / "marks.json", mods::json::dump(list), why)) return false;
        stored = m;
        return true;
    }
    return why = "no mark " + std::to_string(id), false;
}

bool set_field(const std::string& dir, int id, const std::string& key, const Value& value, Value& stored, std::string& why) {
    std::lock_guard<std::mutex> lk(g_file_mu);
    Value list;
    if (!load(dir, list, why)) return false;
    for (Value& m : list["marks"].array) {
        if (m.get("id").type != Value::Number || int(m.get("id").number) != id) continue;
        if (value.type == Value::Null) m.object.erase(key);
        else m[key] = value;
        if (!write_file(fs::path(dir) / "marks.json", mods::json::dump(list), why)) return false;
        stored = m;
        return true;
    }
    return why = "no mark " + std::to_string(id), false;
}

uint64_t added() {
    std::lock_guard<std::mutex> lk(g_added_mu);
    return g_added;
}

bool wait_added(uint64_t seen, int ms) {
    std::unique_lock<std::mutex> lk(g_added_mu);
    return g_added_cv.wait_for(lk, std::chrono::milliseconds(ms), [&] { return g_added > seen; });
}

Image scale(const Image& a, uint32_t w, uint32_t h) {
    Image out;
    out.w = w, out.h = h;
    out.rgba.assign(size_t(w) * h * 4, 0);
    if (!a.w || !a.h || a.rgba.size() < size_t(a.w) * a.h * 4) return out;
    for (uint32_t y = 0; y < h; y++) {
        const uint32_t y0 = uint32_t(uint64_t(y) * a.h / h), y1 = std::max(y0 + 1, uint32_t(uint64_t(y + 1) * a.h / h));
        for (uint32_t x = 0; x < w; x++) {
            const uint32_t x0 = uint32_t(uint64_t(x) * a.w / w), x1 = std::max(x0 + 1, uint32_t(uint64_t(x + 1) * a.w / w));
            uint64_t sum[4] = {};
            for (uint32_t yy = y0; yy < y1 && yy < a.h; yy++)
                for (uint32_t xx = x0; xx < x1 && xx < a.w; xx++)
                    for (int k = 0; k < 4; k++) sum[k] += a.rgba[(size_t(yy) * a.w + xx) * 4 + k];
            const uint64_t n = uint64_t(std::min(y1, a.h) - y0) * (std::min(x1, a.w) - x0);
            for (int k = 0; k < 4; k++) out.rgba[(size_t(y) * w + x) * 4 + k] = uint8_t(n ? sum[k] / n : 0);
        }
    }
    return out;
}

double diff_score(const Image& a, const Image& b) {
    if (!a.w || !a.h || !b.w || !b.h) return 1;
    const Image x = scale(a, 160, 90), y = scale(b, 160, 90);
    double total = 0;
    for (size_t i = 0; i < size_t(160) * 90; i++) {
        auto lum = [](const uint8_t* p) { return 0.2126 * p[0] + 0.7152 * p[1] + 0.0722 * p[2]; };
        total += std::fabs(lum(&x.rgba[i * 4]) - lum(&y.rgba[i * 4])) / 255.0;
    }
    return total / (160.0 * 90.0);
}

Image sheet(const std::vector<const Image*>& parts, uint32_t cell_w, uint32_t cell_h) {
    Image out;
    const uint32_t gap = 4, n = uint32_t(parts.size());
    out.w = n * cell_w + (n ? n - 1 : 0) * gap, out.h = cell_h;
    out.rgba.assign(size_t(out.w) * out.h * 4, 255);
    for (uint32_t i = 0; i < n; i++) {
        Image cell;
        if (parts[i] && parts[i]->w) cell = scale(*parts[i], cell_w, cell_h);
        else {
            cell.w = cell_w, cell.h = cell_h;
            cell.rgba.assign(size_t(cell_w) * cell_h * 4, 128);
        }
        for (uint32_t y = 0; y < cell_h; y++)
            std::copy_n(&cell.rgba[size_t(y) * cell_w * 4], size_t(cell_w) * 4, &out.rgba[(size_t(y) * out.w + i * (cell_w + gap)) * 4]);
    }
    for (size_t i = 3; i < out.rgba.size(); i += 4) out.rgba[i] = 255;
    return out;
}

std::string check_state(bool resolved, double score) {
    if (!resolved) return "open";
    return score > kChanged ? "changed" : "unchanged";
}

std::string summary(int unchanged, int changed, int open, int background, int not_checked) {
    return std::to_string(unchanged) + " unchanged, " + std::to_string(changed) + " changed, " + std::to_string(open) + " open, " +
           std::to_string(background) + " checked in the background game, " + std::to_string(not_checked) + " on other stages (not checked)";
}

std::string hex(const uint8_t* p, size_t n) {
    static const char* d = "0123456789abcdef";
    std::string s;
    s.reserve(n * 2);
    for (size_t i = 0; i < n; i++) s += d[p[i] >> 4], s += d[p[i] & 15];
    return s;
}

bool unhex(const std::string& s, std::vector<uint8_t>& out) {
    out.clear();
    if (s.size() % 2) return false;
    auto v = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
    for (size_t i = 0; i < s.size(); i += 2) {
        const int a = v(s[i]), b = v(s[i + 1]);
        if (a < 0 || b < 0) return false;
        out.push_back(uint8_t(a * 16 + b));
    }
    return true;
}

}  // namespace editor::marks
