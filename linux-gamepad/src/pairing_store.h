// This device's pairing (runtime/src/remote_pad/pairing.h): its random id and, per computer (the address as
// typed), the token that computer gave it. As android-gamepad's Pairing.java, in one file:
// $XDG_CONFIG_HOME/wwhd-gamepad/pairing (~/.config when XDG_CONFIG_HOME is unset or not absolute).
//
// The token lets anyone who has it be this GamePad, so the file is the user's alone: the directory 0700, the
// file 0600, written to a temporary file and renamed over the old one. One that is a symlink, not a regular
// file, someone else's, readable by others or too large is refused, not read.
#pragma once
#include "remote_pad/protocol.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace gamepad {

class PairingStore {
public:
    static constexpr size_t kMaxBytes = 16 << 10;
    static constexpr size_t kMaxTokens = 64;  // the oldest is forgotten beyond this

    // the default directory; nullopt: neither an absolute XDG_CONFIG_HOME nor an absolute HOME
    static std::optional<std::string> default_dir();
    // a label is an address: letters, digits and . _ : % [ ] -, at most 253
    static bool valid_label(const std::string& label);

    explicit PairingStore(std::string dir) : dir_(std::move(dir)) {}

    // false and *error: the file is there but refused (above), or unreadable. A missing file is an empty store.
    bool load(std::string* error);
    // this device's id, made (random) and saved on first use; false and *error when it cannot be saved
    bool id(remote_pad::Bytes16* out, std::string* error);
    std::optional<remote_pad::Bytes16> token(const std::string& label) const;
    bool set_token(const std::string& label, const remote_pad::Bytes16& token, std::string* error);

    std::string path() const { return dir_ + "/pairing"; }

private:
    bool save(std::string* error);
    std::string dir_;
    std::optional<remote_pad::Bytes16> id_;
    std::vector<std::pair<std::string, remote_pad::Bytes16>> tokens_;  // oldest first
};

}  // namespace gamepad
