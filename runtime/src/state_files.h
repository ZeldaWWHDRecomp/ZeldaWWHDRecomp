// Portable save state file names and which slot kinds a cloud-sync mode covers.
// Pure code shared by savestate.cpp and the chosen save folder's state sync (mods/save_folder.h).
#pragma once
#include <string>

namespace state_files {

inline constexpr int kManualSlots = 5;
inline constexpr int kAutoSaves = 3;
inline constexpr const char* kAutoSubdir = "autosave";
inline constexpr const char* kExtension = "wwstate";
inline constexpr const char* kRecordsSuffix = ".records";
inline constexpr const char* kLastSessionBase = "last_session";

inline std::string manual_base(int slot) { return "slot" + std::to_string(slot); }
inline std::string auto_base(int n) { return "autosave" + std::to_string(n); }
inline std::string state_filename(const std::string& base) {
    return base + "." + kExtension;
}
inline std::string records_filename(const std::string& base) {
    return state_filename(base) + kRecordsSuffix;
}

// mode 0: no sync; 1: manual slots 1..5; 2: manual slots, Last session and Auto save 1..3.
inline bool sync_manual(int slot, int mode) { return mode >= 1 && slot >= 1 && slot <= kManualSlots; }
inline bool sync_auto(int n, int mode) { return mode >= 2 && n >= 1 && n <= kAutoSaves; }
inline bool sync_last_session(int mode) { return mode >= 2; }

}  // namespace state_files
