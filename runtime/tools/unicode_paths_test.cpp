// Paths with characters of any script (issue #969: a game file in a Cyrillic folder was "not found"). The port keeps
// paths as UTF-8 strings; on Windows its programs carry the UTF-8 active code page manifest (cmake/windows), so the C
// and C++ libraries' narrow calls take them as they are. A folder and a file named with Cyrillic, CJK and an emoji
// (a character outside the Basic Multilingual Plane: UTF-16 surrogates on Windows) are made, written, found and read
// with each way the runtime opens files: fopen, std::ofstream / std::ifstream from a narrow string and from a path,
// std::filesystem from a UTF-8 string, and a directory listing that gives the same name back. Synthetic files only.
#include <cassert>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#ifdef _WIN32
#include <windows.h>
#endif

namespace fs = std::filesystem;
// a path as UTF-8 bytes (u8string is a std::u8string in C++20)
static std::string utf8(const fs::path& p) { const auto u = p.u8string(); return std::string(u.begin(), u.end()); }

int main() {
#ifdef _WIN32
    if (GetACP() != CP_UTF8) std::fprintf(stderr, "Expected the manifest's ANSI code page 65001, got %lu\n", static_cast<unsigned long>(GetACP()));
    assert(GetACP() == CP_UTF8);
#endif
    // "Тест-测试-🌊" (Cyrillic, CJK, an emoji) and a file "игра 游戏 🎮.wux" in it
    const std::string folder_name = "\xd0\xa2\xd0\xb5\xd1\x81\xd1\x82-\xe6\xb5\x8b\xe8\xaf\x95-\xf0\x9f\x8c\x8a";
    const std::string file_name = "\xd0\xb8\xd0\xb3\xd1\x80\xd0\xb0 \xe6\xb8\xb8\xe6\x88\x8f \xf0\x9f\x8e\xae.wux";
    const fs::path root = fs::temp_directory_path() /
        fs::u8path("wwhd-unicode-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const fs::path folder = root / fs::u8path(folder_name);
    fs::create_directories(folder);
    assert(fs::is_directory(folder));
    // the runtime's usual way: a UTF-8 string, folder + "/" + name
    const std::string base = utf8(root) + "/" + folder_name;
    const std::string file = base + "/" + file_name;
    { std::ofstream out(file, std::ios::binary); out << "synthetic image"; assert(out.good()); }
    assert(fs::is_regular_file(fs::u8path(file)));
    assert(fs::file_size(fs::u8path(file)) == 15);
    { FILE* f = std::fopen(file.c_str(), "rb"); assert(f); char text[16] = {}; assert(std::fread(text, 1, 15, f) == 15); std::fclose(f); assert(std::string(text) == "synthetic image"); }
    { std::ifstream in(fs::u8path(file), std::ios::binary); std::string text; std::getline(in, text); assert(text == "synthetic image"); }
    { FILE* f = std::fopen((base + "/" + "second.txt").c_str(), "wb"); assert(f); assert(std::fputs("x", f) >= 0); assert(std::fclose(f) == 0); }
    // a listing gives the names back as they were written
    bool seen = false;
    for (const auto& entry : fs::directory_iterator(fs::u8path(base))) seen |= utf8(entry.path().filename()) == file_name;
    assert(seen);
    fs::rename(fs::u8path(file), fs::u8path(base + "/renamed \xf0\x9f\x8c\x8a.wux"));
    assert(fs::exists(fs::u8path(base + "/renamed \xf0\x9f\x8c\x8a.wux")) && !fs::exists(fs::u8path(file)));
    fs::remove_all(root);
    assert(!fs::exists(root));
    std::printf("unicode_paths_test: Cyrillic, CJK and emoji folder and file names: fopen, streams, filesystem, listing, rename passed\n");
    return 0;
}
