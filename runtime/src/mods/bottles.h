// SPDX-License-Identifier: MPL-2.0
// Tingle Bottles through a server the player chooses (docs/tingle-bottles.md): the settings, the bottles received
// (fetched on a background thread) and the queue of what the player sends. Off until the player joins a server; the
// game side (nn::olv) is hle/nn_olv.cpp, the Settings tab mods/bottles_tab.cpp. No server address is built in.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "../bottles/client.h"

namespace mods::bottles {

inline constexpr char kWarning[] =
    "This server is run independently, not by the Wind Waker HD port project. Its operator is responsible for what "
    "is posted there and can see your IP address and what you send.";

// joined a server and switched on: Miiverse answers
bool active();
// this build has the hooks Bottles needs
bool available();
// active() as it was when first asked (at launch, by the game's font): received text shows only if true
bool active_at_launch();
// the game's Miiverse thread (it downloads and stores bottles there), for the hook on its picture decode wait
void game_downloads_here();
bool on_download_thread();

struct Status {
    bool on = false;
    std::string server, secret, name, message;  // message: what last happened, in words
};
Status status();
void set_on(bool on);
void set_name(const std::string& name);
bool joined_before(const std::string& address);

// asks a server who it is (only after the player accepted kWarning for it); the answer appears in query()
struct Query {
    bool busy = false, done = false, ok = false;
    std::string address, fingerprint, why;
    ::bottles::ServerInfo info;
    bool joining = false, joined = false;  // join() was asked for / the server let us in
    std::string join_why;                  // or why it did not
};
void ask_server(const std::string& address);
Query query();
// the server of the last query: signs in first, and only if that works keeps its key and switches on
void join(const std::string& secret);
void cancel_query();  // closes the question, also one waiting for its answer
void forget(const std::string& address);

// the bottles received, hidden senders left out, newest first
std::vector<::bottles::Post> received();
bool image_of(const std::string& id, ::bottles::Bytes& out);
void report(const std::string& id, const std::string& reason);
bool reported(const std::string& id);  // the server took a report of it (this session)
void hide_sender(uint32_t author);
int hidden_count();
void unhide_all();
void yeah(const std::string& id);
void refresh();

// sends on the background thread; the result (and why not) is read with take_sent()
void send(::bottles::Post post);
bool take_sent(bool& ok);

}  // namespace mods::bottles

namespace mods::bottles::ui {
void register_tab();
}
