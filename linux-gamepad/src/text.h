// Text from the network (the computer's name) or from a file, made safe to show or log.
#pragma once
#include <cstddef>
#include <string>
#include <string_view>

namespace gamepad {

// Valid UTF-8 kept, at most max_bytes (never cut inside a character); control characters (C0, DEL, C1)
// and the bidirectional overrides dropped; a malformed byte becomes '?'.
std::string printable(std::string_view s, size_t max_bytes = 255);

}  // namespace gamepad
