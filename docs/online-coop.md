# Online co-op (experimental)

Play *The Wind Waker HD* together with up to three friends. Each player runs their own copy of this port with their
own copy of the game. One player hosts, the others join: the games talk to each other directly, without a server.
(The code for playing through a server is in the source but not offered in this release, see
[below](#through-a-server-not-offered-in-this-release).)

The online co-op code comes from [Galvakron's ZeldaWWHDRecompMP](https://github.com/Galvakron/ZeldaWWHDRecompMP)
(MPL-2.0), co-op work by Galvakron and AsadSi.

## Building it

The desktop releases (macOS, Linux, Windows) have online co-op, switched off until you turn it on in Settings. The
Android app and the optional [decomp build](decomp-build.md) don't have it yet.

From source, translate the game code with the online hooks. CMake then turns `WWHD_ONLINE` on for a new desktop build
folder (in a folder configured before, add `-DWWHD_ONLINE=ON`):

```sh
python3 tools/recomp/recomp.py game/code/cking.rpx build/gen --online-hooks
cmake -S . -B build/cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build/cmake -j 4
```

A build without the two has none of the online code.

## Before you start: privacy and safety

Online co-op connects your game to the other players' games. **They see your IP address, and you see theirs.** An
IP address can reveal your approximate location. Only play with people you trust.

**The traffic is not encrypted.** Someone on the network between you could read it (voice chat too) or forge it.
Play on a local network or a VPN such as [Tailscale](https://tailscale.com); over the open internet a VPN is what
we recommend.

Who can join your game:

- **The join code.** The host's screen shows a code of six letters and digits; friends type it in to join. A new
  code can be made at any time (players already in stay). After five wrong codes an address is ignored for a
  minute, and after thirty wrong ones in total nobody new gets in for a minute.
- **Where they come from.** By default only players on the same computer, the local network or a VPN are let in
  (the address ranges 10.x, 172.16 to 172.31, 192.168.x, 169.254.x, 127.x and 100.64 to 100.127, which includes
  Tailscale). **Let players from the internet in** (off by default) allows any address; the join code is still
  asked. A VPN that uses other addresses needs this switch too.

The code keeps strangers from joining. It is not encryption: it is sent as it is.

Nothing is sent over the network until you switch online co-op on and accept the notice in the game. It stops
when you switch it off. When the notice changes, you are asked to accept it again.

## Your save

- Shared progress is written into **your own Quest Log** when you save, as in the other players'
  games. Nothing is ever taken away: a flag or item one player has is added for the others, never
  cleared. When players join, each dungeon's small keys are the higher of their counts, and of the sword,
  shield, bow, picto box and sail the better one is taken. Loading an older Quest Log or save state takes
  nothing from the others: what you load without is not removed from their games.
- Before your first online session the game makes a **backup** of your save in the `online-backups`
  folder of your user folder.
- We recommend a **new Quest Log just for co-op**.

## Who can play together

- Everyone needs a version of the port with the same online co-op version, and the **same game**:
  the same region and version (and, for randomized games, the same seed).
- The normal build and the decomp build can play together.
- A player with another game or another co-op version is refused with a message saying why.

## How to play

Open **Settings > Online** (Esc, or hold Select on a controller), or the **Online** tab of the settings page in the
pause menu.

1. Read the privacy notice and accept it.
2. Switch **Online co-op** on.
3. **Host on this computer**: tell your friends your address and the **join code** shown there.
   Or **Join a friend**: enter the host's address (an IP address or a name, e.g. a Tailscale name) and the host's
   join code.
4. Pick your name and tunic colour.

The host's UDP port (7777 unless you change it) must be reachable from the other players. On a VPN such as
Tailscale nothing else is needed. The status line shows who is connected; **Go to** takes you to a friend. A game
that is refused says why (wrong join code, another game or version, the game full, mods that differ).

**Stay together** (off by default) plays the fork's way: you play in the host's world, your own saves are off,
going somewhere the host isn't asks the host first, and you go back to the title screen when the host leaves. Each player switches it on: a guest
with it off does not take the host's world, and is told so. Through a server that goes for every guest, also the one
the server makes the party's new leader (and when the host's connection is lost): nobody carries the old host's world
on. The party stays, and when the new leader starts a Quest Log the others join their world.

For scripted tests the environment variables `WWHD_COOP=host[:port]` or `WWHD_COOP=join:<address>[:port]`,
`WWHD_COOP_NOTICE_OK=1`, `WWHD_COOP_CODE` (the join code, on every side), `WWHD_COOP_NAME` and
`WWHD_COOP_TUNIC=0..3` do the same.

## Voice chat

**Voice chat** (Settings > Online, or the Online page of the pause menu) is **off by default**, and each player
switches it on for themselves. While it is off, your microphone is not used and you hear nobody. While it is on,
what you say is sent to the other players who have it on (through the host, for guests). It is not recorded or
stored, and like the rest of the traffic it is not encrypted. The system asks for the microphone the first time.

- You are heard at your Link, from the camera: full volume close by, quieter further off, silent beyond about two
  ship lengths, and not at all from another area.
- It opens when you speak, or with **Push to talk** on, only while you hold the talk key (**Y** unless you change
  it in Settings > Controls, under Online). There is no controller button for it.
- **There is no echo cancellation or noise suppression.** Use headphones, or the others hear themselves.
- **Mute voice** next to a player in Settings > Online stops their voice until you close the game.
- About 65 kbit/s for each player talking, nothing in silence.

## Two players on one computer

**Settings > Online > Play on this computer** (Windows, Linux, macOS) starts a second copy of the game for a second
player and connects the two within this computer (127.0.0.1 only: nothing is reachable from the network). Accept the
privacy notice, leave Online co-op off, choose a controller for each player and press the button.

- **Windows:** side by side or top and bottom, without borders, each on half of one screen, or one per screen. **Fill
  the window** gives each half a matching picture shape; off keeps 16:9 with black bars. The GamePad has no window of
  its own: it appears over the picture while the game has a menu up.
- **Controllers:** each game reads only its own, also while its window is not in front. With two identical controllers
  player 2's game may ask to hold L + R on its controller. Keyboard and mouse go to the window in front (click it).
- **Sound** comes from player 1's game.
- **Player 2's save and settings** are its own, in `local-coop/player2` in your user folder. They start as a copy of
  yours the first time and are kept from then on; delete that folder to copy again. Shared progress works as with a
  friend (below). Mods that change the game must be the same in both games.
- **Closing:** closing player 2's game gives player 1's window and controllers back. Closing player 1's game closes
  player 2's too.
- **Steam Gaming Mode** shows one window at a time. This is untested there and likely does not work: use Desktop Mode.
  On Wayland programs cannot place their windows; move them yourself.

To give any copy one controller without the button: **Settings > Controls > Use only one controller**, or the
`WWHD_CONTROLLER` environment variable.

## What is shared

- **The other players** are shown as Link in their own tunic, with their animations, sword and items,
  in the same room as you. You hear their sword, steps and grunts where they are. Players push each
  other.
- **Their look:** a player who chose Link's colours (hair, skin, eyes, tunic and details: the dyer on Windfall,
  the `link-appearance` mod) is shown in them, also while they try colours on her page. Where their look leaves
  the tunic as it is, their co-op tunic colour shows.
- **Their items:** you see what they hold, throw and fire. Their bombs, and the Bomb Flowers they throw, go off in
  your game too. The flower plants themselves are your own: one they pick still grows in your game.
- **The story and items:** story events, chests, switches, pickups, small keys and dungeon items,
  sunken treasure, items, songs, pearls, the Triforce, charts and maps, heart containers and bag
  sizes. A chest or door another player opens in a room you are in opens for you too.
- **Heart pieces:** when two players found different pieces or containers apart, both get the max life
  for all of them: it is raised, about ten seconds after they are together, to what the recorded pieces add up to, and
  never lowered. For this, three side-quest rewards are shared too: once one of you read the letter from Baito's
  mother, Hoskit's girlfriend or Komali's father, or won Salvatore's barrel game or the squid battle, the others have
  had that reward as well. With a randomizer, a mod that replaces stages or a gameplay mod package, max life is not
  worked out this way: the larger of the players' is taken.
- **Monsters:** the monsters placed in a place are run by one player's game; everyone's hits count,
  and a monster killed stays dead while someone is in that place.
- **The time of day and the weather at sea** follow your party's leader. When you are somewhere the game lets
  time pass, your clock moves toward the leader's over a few seconds; at sea, rain and storms come and go with
  the leader's. If anyone in the party plays the Song of Passing, the time changes for the whole party. Where the
  game holds the time or the weather (dungeons, houses, cutscenes, story nights and storms), it stays as the game
  has it. Players outside your party keep their own.

**What stays your own:** your hearts and magic, your rupees (unless the party shares gains), arrows, bombs,
bottle contents, bags, item buttons, where you start after loading, your name and options,
side-quest counters and minigame records, a dungeon's or room's temporary state (moving platforms, water,
blocks you pushed), and things the game resets on its own (what happened today or this week, one visit to a
place). Story changes another player makes while you are in a cutscene or talking to someone reach you when it
ends.

## Boats

Everyone sails their own boat, and the others see it with you in it. A friend in your party can ride along
on your boat: when you sail and they are close by (swimming or standing, not in their own boat), they choose
**Go to** you and land on the back of your boat. They stay on it while you sail and turn, and jump off to
leave. If you stop sailing, go out of sight or leave the party, the boat is gone under their feet and they
drop into the sea. Riding needs the rider's own boat somewhere in the sea (the game uses it to hold the
deck), so it works once you have the King of Red Lions.

## Emotes

While you're online, press **Alt+1** to **Alt+5** on the keyboard, or pick an emote under **Emotes** in
Settings > Online or on the Online page of the pause menu: Wave, Cheer, Yes, Surprised or Look around. Your own Link
does it, and the other players see him do it at the same time: players near you who aren't in your party see it too.
A small bubble over his head names the emote while it plays. An emote you pick in a menu plays when you close the
menu. You can change the keys in Settings > Controls, under Online. You can play one emote a second. The animations
come from your own game files.

Link only emotes while he stands still on the ground with nothing in his hands. When he can't, nothing plays (for
the others either) and a short notice says why:

| Notice "Can't emote now: ..." | When |
|---|---|
| a menu is open | Settings or a game menu is open (a key pressed there; the menu's own Emote button waits until you close it) |
| a cutscene or a talk is on, a text box is open | during cutscenes, talks, item scenes and text boxes |
| on the way to another place | while the next area loads |
| on the boat | riding or steering the boat |
| swimming, climbing, in the air | in the water; on a ladder, a wall, a ledge or a rope; jumping or falling |
| hurt | right after he was hit |
| something is in his hands | sword drawn, an item or something he carries in his hands |
| aiming, crouching | first person, aiming an item; crouching or crawling |
| Link isn't standing still | walking, rolling, attacking or anything else |
| only as Link | while you play as another character |

Moving the stick or pressing any button (attack, item, target, A) ends the emote at once and you have full control
right away; the others see it end too. It also ends if anything from the table above happens. The emote is only the
picture: where Link is, what he does and what he hits stay the game's own, and nothing of it goes into your save.

## Mods

Only mods that change how the game plays count online. Those are built-in mods like Jump anywhere, Climb any wall
or the traversal speeds; packages whose author marked them as gameplay mods; and a randomized game.
Graphics packs, the camera mods, texts and other mods that only change what you see are never sent or checked.

Everyone plays with the host's gameplay mods: the same mods, in the same version, with the same settings. If yours
differ, you can't join, and Settings > Online lists each mod that differs. If you have every mod the host uses
installed, **Use the party's mods** turns them on and your other gameplay mods off. Some mods need a restart for
that; the page says so. Then connect again.

## What stays yours

Your health, magic, rupees, ammunition and bottle contents, and where you are: joining does not move
you. Each player goes where they like.

## When a player leaves

The others play on. If the host leaves, one of the other players becomes the host and the rest join them (the join
code stays the same); with only two players, the one left keeps playing in their own Quest Log.

## Limits

- Up to 4 players. The other players are shown about 60 ms behind, plus the network's delay.
- Each other player shown takes about 0.5 MB of the port's own memory the first time; the game's memory is not
  used for them.
- Friendly fire is on: a sword hit or an arrow on another player costs them half a heart (a heart for spin and
  jump attacks), a bomb's or a cannon shot's blast a heart, but never their last quarter heart. A Deku Leaf's gust
  pushes them, as it pushes things in its way, without damage.
- A game checks what the others send it (values in the game's ranges, message sizes and rates) and drops what
  does not fit. Play with people you trust all the same.
- A player whose game stands still for a while (a long load, shaders compiling) stays in the session, for up to 3
  minutes; a game that closes or loses the network is gone after 5 seconds.
- UDP is needed.
- Only tested with copies on one Mac so far.

## Through a server (not offered in this release)

The source also has a server (`wwhd-online-server`, built along with an online build) with parties of up to 16,
players further away, PvP at sea, blocking, muting and text chat. This release does not show any of it: there is no
server setting in the game. For development, `WWHD_COOP_SERVER_OPTIONS=1` shows the options, and
`WWHD_ONLINE_SERVER=<address>[:port]` connects through a server. See [online-server.md](online-server.md).

**What a server keeps.** A server keeps your party's player keys (the keys behind your friend codes) and your
party's shared progress for up to 72 hours after your party last played. The server's operator can set a different
length. The server program does not write IP addresses to disk; if you are banned, it may keep a scrambled form of
yours. Whoever runs a server controls its data.

**Through a server**: choose **Through a server** and enter the address
of a `wwhd-online-server` you or a friend runs. Everyone on the server sees the others nearby; to play
together, form a party:

- **Your friend code** (e.g. `KQ7F-9MZ2-XD`) is shown on the Online page, with a **Copy** button. It belongs to
  this installation (a key file, `online-identity.key`, in your user folder) and stays the same on every server.
- Enter a friend's code under **Friend's code** and choose **Invite**. They see the invitation in the game and
  under **Invitations** on their Online page, and choose **Join** or **No** (in the pause menu: **Join an
  invitation** or **Decline the invitation**). How many players a party may have is the server's setting: 8
  unless its operator changed it (at most 16). The Online page shows it, and lists your party with a **Go to**
  button for each member. **Leave the party** keeps you online.
- If the party's leader leaves, another member takes over.
- **Saved servers:** every server you connect to is saved (the 10 most recent), with its name. **Use** picks one
  again (in the pause menu, **Saved servers** steps through them); **Forget** removes it.
- The game remembers each server's key from your first visit. If a server at the same address later shows
  another key, the game does not connect and says so: it may be another server using that address. If the
  server's operator says the key changed, **Forget** the server and connect again.
- When the server refuses you or removes you, the status line and a message say why (another game version, a
  full server, invite-only, banned, removed by the operator, or sending too much) and what to do. The game
  does not try again by itself after such a stop; choose **Connect again** (or switch online off and on).

### Players further away

Through a server, players close to you are drawn in full detail. Players further off in the same area are drawn as a
simpler Link, standing, walking or running. At sea, party members are drawn in full detail, with their boat, about as
far as the game draws a ship, also when they sail in the next square; further off, a sailing party member is still
shown on their boat. At sea, players too far away to draw show as dots on a small radar in
the lower left corner, with party members in green. On the Sea Chart (the
MAP page of the menu, with its grid of the Great Sea), each party member out at sea is shown as Link in their tunic
colour with their name, in the square where they are; every other player at sea is a small grey diamond with their
name, and a legend under the chart tells them apart. A player who has PvP on and is close to a safe zone's edge is
not shown to players outside their party, and blocked players never are. The marks are only on that chart, never in
the game view. Settings > Online has a switch for the radar and one each for party members and other players on the
Sea Chart.

### PvP at sea

Through a server that allows it, you can fight other players on the open sea. Your switch is **PvP at sea**, in
Settings > Online and on the Online page of the pause menu. It is on by default. Two players can only hurt each
other when both have it on. A server can also turn PvP off, or turn it on for everyone (then the switch is hidden).

- **Where:** only on the open sea. Never inside buildings, caves or dungeons, and never while a cutscene, a talk,
  a shop or a menu is on.
- **Safe zones:** the big islands and a ring of water around them are safe. That means the towns and the islands
  where dungeons start, such as Windfall, Outset, Dragon Roost and Forest Haven. Small islands are not safe.
  - A note tells you when you enter a safe zone or the PvP waters.
  - The radar shows the borders of the safe zones near you in blue.
  - Players who can fight you have a small red mark over their heads and show as red dots on the radar.
- **Protection:**
  - **After leaving a safe zone:** you are protected for about 12 seconds. Attacking ends it early.
  - **Fleeing into a safe zone mid-fight:** you are only safe after about 10 seconds.
  - **Near the borders:** players with PvP on who are just outside a safe zone don't show on other players' radars.
- **Weapons:** the boat's cannon, arrows, bombs, the boomerang, and the sword up close. The server checks every
  hit, and your game checks it again before it costs you hearts. You see other players' cannon shots and bomb
  blasts, but they can't hurt you by themselves; only a hit the server confirmed costs hearts.
- **Knockout:** a hit that would take your last heart knocks you out instead. There is no game-over screen.
  - You lose part of your wallet: 10% by default, at most 100 rupees. The rupees are gone; the attacker gets
    nothing. Nothing else in your save changes, and the loss counts once you save.
  - You come back with full hearts at the edge of the nearest safe zone, on your boat if you had it, and are
    protected for a while.
  - The same player can't knock you out again and again: after two knockouts in a few minutes, their hits on
    you stop counting for a while.
- **Your party** fights only with the party's friendly fire switch (off by default), as before, never through
  PvP.
- **Blocking** a player ends PvP between you.

### Blocking and muting

Through a server you can block or mute players outside your party. Use the list of nearby players in
Settings > Online, or **Block the nearest player** / **Mute the nearest player** on the Online page of the pause
menu.

- **Blocked:** you and they don't see each other any more. No Link, sounds, effects, emotes or radar dot, and
  the server stops passing their messages to you.
- **Muted:** you still see them, but hear no sounds and see no emotes or chat lines from them.

The list is kept between sessions and on every server. Undo an entry in Settings > Online. Party members can't be
blocked; leave the party instead.

### Chat

Through a server that has chat, you can write to the other players. The chat box sits on the left of the picture,
between your hearts and the sea radar. It has a tab for each channel:

- **Party:** your party members. This is the tab you start on.
- **Global:** everyone on the server. Only there if the server allows it.

New lines in the open tab show in the box for a few seconds, then fade. Party members' names are green. Lines for the
other tab don't show in the box: that tab shows how many are unread until you switch to it.

**Writing:**

| | Open the chat | Switch tabs | Send | Cancel |
|---|---|---|---|---|
| Keyboard | **T** | **Tab**, or click the tab | **Enter** | **Esc** |
| Controller and touch | **Chat** on the Online page of the pause menu, or a button you bind | **L** / **R**, or tap the tab | **A** on a line | **B** |

With a controller or on a phone, the chat menu offers quick phrases (Follow me, Wait for me, Thanks!, Over here,
Let's go, Need help) and **Type a message...**, which opens the on-screen keyboard. A line goes to the tab that is
open. Change the keyboard key, or bind a controller button, in Settings > Controls under Online (Chat). Enter isn't
used to open the chat because it is the game's pause button.

- A line can have as many characters as the server allows (120 unless its operator changed it). You can type the
  characters the game's font has, as in the game's own name entry.
- The server limits how fast you can write (5 lines in 10 seconds by default) and may filter words (shown as
  `***`). A line it doesn't pass on shows in your box as "Not sent", with the reason.
- **Settings > Online** (and the Online page of the pause menu) has a switch for each channel, both on by default.
  **Off** removes that tab: you get nothing on it and can't send on it.
- **Mute a player's chat:** **Mute chat** next to a party member, or next to a name under "Recent in the chat" in
  Settings > Online. Their lines are never shown to you again; **Unmute** under "Chat muted" undoes it. The list is
  kept between sessions and on every server. Players you muted or blocked in "Blocking and muting" are not shown
  either.
- The server never keeps chat lines unless its operator turned on a chat log; ask the operator. It may also mute
  a player's chat.
- Played directly (without a server) there is no chat.

