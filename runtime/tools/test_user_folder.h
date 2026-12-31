// A test started by hand, not by ctest (which gives every test its own WWHD_USER_DIR, CMakeLists.txt
// wwhd_isolate_test_user_folders), must not write the player's controls.json either: the input code saves it when
// the Automatic face buttons follow a test's pad. Call first in main.
#pragma once
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <string>

inline void use_test_user_folder(const char* test) {
    const char* user = std::getenv("WWHD_USER_DIR");
    const char* controls = std::getenv("WWHD_CONTROLS");
    if ((user && *user) || (controls && *controls)) return;
    const auto dir = std::filesystem::temp_directory_path() /
                     (std::string(test) + "-user." + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(dir);
#ifdef _WIN32
    _putenv_s("WWHD_USER_DIR", dir.string().c_str());
#else
    setenv("WWHD_USER_DIR", dir.string().c_str(), 1);
#endif
}
