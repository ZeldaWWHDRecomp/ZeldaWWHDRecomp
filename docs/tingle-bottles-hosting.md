# Hosting a Tingle Bottle server

`wwhd-bottle-server` is one program with one config file and one data folder. Players type its address into
Settings > Bottles ([tingle-bottles.md](tingle-bottles.md)). There is no server list: you give the address to your
players yourself. The project does not run, check or endorse any server. The game tells every player:

> This server is run independently, not by the Wind Waker HD port project. Its operator is responsible for what is
> posted there and can see your IP address and what you send.

The commands below were run on macOS (Apple silicon), except where marked **untested**.

## What you need

- A computer that stays on while people play, with a C++20 compiler, CMake 3.20 or newer and this repository.
  Linux and Windows builds of the server are **untested**.
- One TCP port reachable by your players (default 7790). At home: forward that port on your router to the computer
  and allow it in the firewall (**untested**; see your router's manual). If your provider gives you no public
  address, use a rented server or a private network your group already has.
- Little disk: each bottle is under 256 KB, so 500 bottles are under 128 MB.

## Build and start

In the repository:

    cmake -S server/bottles -B build-bottles -DCMAKE_BUILD_TYPE=Release
    cmake --build build-bottles -j2
    (cd build-bottles && ctest)

In an empty folder of your own (`$B` below is the built `wwhd-bottle-server`):

    $B init          # writes bottle-server.conf
    # edit bottle-server.conf
    $B run           # Ctrl-C stops it

The example config is refused until you change its secret. `run` prints the port and the start of the server's key.

## Private or public

Private (the default), for people you know:

    name = Our crew
    contact = ask Anna
    rules = Be kind. No personal details.
    secret = a long sentence only your players know

Public, open to anyone who has the address:

    name = Great Sea post office
    contact = an address where you read reports
    rules = your rules
    open = true

A public server needs a `contact`, and new bottles **wait for your approval** (`approval = false` turns that off;
think twice). Other settings, with their defaults: `port = 7790`, `listen = 0.0.0.0`, `data = bottle-data` (a relative folder is next to the config file),
`expire_days = 30`, `max_posts = 500`, `max_pending = 100`, `posts_per_hour = 6`, `requests_per_minute = 120`,
`new_keys_per_ip_per_day = 5` (public servers only). The config is read at start; restart after a change.

## Moderation

Run these in the server's folder, also while the server runs:

    $B list               # all bottles, newest first
    $B list pending       # waiting for approval
    $B list reported      # reported by players
    $B show ID            # text, place, sender key, reports; writes the picture to ID.jpg
    $B approve ID         # or: approve all
    $B delete ID
    $B ban ID             # bans the sender's key and address, deletes their bottles
    $B bans
    $B unban KEY_OR_ADDRESS
    $B add Tetra "Ahoy" picture.jpg Windfall    # a bottle of your own (picture: baseline, not progressive, JPEG up to 800x450)

Look at `list pending` and `list reported` often: nothing notifies you. A ban holds a player's key and IP address.
Someone determined can get new ones, so a public server still needs watching.

## Keeping it running, updating, backups

Run it under your system's service manager or in a terminal multiplexer (**untested**; no service file or
container image is provided). To update, pull the repository, build again and restart.

Back up the config and the data folder (with the server stopped for a consistent copy):

    tar czf backup.tgz bottle-server.conf bottle-data

`bottle-data/server.key` is the server's identity. Players' games keep it: if it is lost they are refused until
they "Forget this server" and join again. Keep it private. The backup holds players' texts, pictures and IP
addresses: protect it and delete old ones.

## Transport security

Connections are always encrypted (the online co-op server's cryptography: X25519, XChaCha20-Poly1305, Ed25519).
The server proves its key; the game pins it on the first visit, so compare the start of the key with your players
if that matters. There is no certificate to set up. This protocol has not had an independent security review.

## Your responsibilities

You host other people's messages and pictures. Publish rules and a contact, act on reports, tell players what you
keep (their bottles and IP address, for `expire_days`) and delete on request. A **public** server may bring legal
duties where you or your users are, for example the EU Digital Services Act's notice-and-action rule, the UK Online
Safety Act's risk assessment for user-to-user services with UK users, and the GDPR, including the age at which a
child can consent. Check the law that applies to you before opening one. This is not legal advice.
