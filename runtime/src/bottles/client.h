// SPDX-License-Identifier: MPL-2.0
// One exchange with a Tingle Bottle server, for the game's background thread and the tests. No UI, no game.
#pragma once
#include <string>

#include "link.h"

namespace bottles {

class Session {
public:
    // connects and checks the server's key; `pinned` all zero: any key, returned in it
    bool open(const std::string& address, uint8_t pinned[32], std::string& why);
    bool info(ServerInfo& out, std::string& why);
    bool auth(const online::proto::crypto::Identity& me, const std::string& secret, std::string& why);
    bool list(std::vector<ListEntry>& out, std::string& why);
    // the picture of a received post is decoded and encoded again before it is returned
    bool get(const std::string& id, Post& out, std::string& why);
    bool put(const Post& p, std::string& id, std::string& why);
    bool yeah(const std::string& id, std::string& why);
    bool report(const std::string& id, const std::string& reason, std::string& why);
    void deadline(int seconds) { link_.deadline(seconds); }
    // the last failure was the server saying no to this player (not a lost connection or the request limit)
    bool refused() const { return refused_; }

private:
    bool ask(const Bytes& request, Bytes& reply, std::string& why);
    Link link_;
    bool refused_ = false;
};

// parses a server's reply body (after its status byte); used by Session and the fuzz test
bool decode_info(online::proto::Reader& r, ServerInfo& out);

}  // namespace bottles
