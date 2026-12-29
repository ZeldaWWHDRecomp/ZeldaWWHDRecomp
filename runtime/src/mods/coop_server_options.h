// SPDX-License-Identifier: MPL-2.0
// The first release offers direct play only (Host / Join): connecting through a server, the server's settings and the
// controls of what only a server gives (chat, parties, PvP at sea, strangers, the radar) are not shown. The server
// code and its tests stay: WWHD_COOP_SERVER_OPTIONS=1 shows them, and so does WWHD_ONLINE_SERVER=<address>.
#pragma once
#include <cstdlib>

namespace mods::coop {
inline bool server_options() {
    static const bool on = [] {
        const char* e = std::getenv("WWHD_COOP_SERVER_OPTIONS");
        return (e && std::atoi(e) != 0) || std::getenv("WWHD_ONLINE_SERVER");
    }();
    return on;
}
}  // namespace mods::coop
