# Tingle Bottles through a server

Miiverse is gone, so the port can send Tingle Bottles through a server that somebody runs themselves. It is **off
until you join one**. No server address is built in and there is no list of servers: you type the address the host
gave you.

**Status: experimental.** Tried on macOS with two runs of the game and a server on the same computer: a text
bottle sent from one was received, picked up and read in the other. In the decomp version, receiving
(with a pictograph) and sending a text bottle were tried the same way; a randomized game has not been run. Not tried: sending with a pictograph, typing
the message by hand (the test supplied it), joining through Settings, Windows and Linux.

> This server is run independently, not by the Wind Waker HD port project. Its operator is responsible for what is
> posted there and can see your IP address and what you send.

## Joining

Settings (Esc) > Bottles: type your name and the server's address (`name` or `name:port`, default port 7790), and
the join secret for a private server. Press "Join this server...", read the warning, then "I understand: contact
this server". Nothing is sent to the address before that. The server's name, contact and rules appear; "Join"
keeps its key. If the key ever differs, the game refuses to connect.

Restart the game after joining: received names and messages are drawn with a stand-in for the console's font that
is chosen at launch.

Desktop only (macOS, Windows, Linux). The Android build does not have it. The decomp version has it. A randomized
game has it if the randomizer left the 24 functions Bottles hooks exactly as in your original game; this is checked
when the game is built (USA and EU; for JP there is no reference yet, so a randomized JP game does not have it, and
Settings > Bottles says so).

## Privacy

- Sent: your chosen name, the message, the pictograph, the name of the place, your Yeahs and reports, and a key.
  Your install makes a different key for each server.
- The server stores your bottles with your IP address until they expire or the operator deletes them.
- Strangers may see what you send, and you may see content the operator has not reviewed. Do not send personal
  details.
- The connection is encrypted between your game and the server. It is not end-to-end: the operator can read
  everything.
- A received pictograph is decoded and encoded again before the game sees it. Its figurine data is never passed on.

## Bad bottles

Settings > Bottles lists what you received, each with "Report to the operator" and "Hide this sender". Hiding is
kept on your computer. Only the operator can delete a bottle or ban a player.

## Decomp version

Bottles hooks the game's JPEG decode request (02036474) so that a received pictograph can't hang the game. The hook
is chosen when the game is built, so in the decomp version that one function runs as recompiled code instead of the
decompiled one also while Bottles is off (the hook then only passes the call on).

## Limits

No handwritten notes, comments or profile pages. The game asks for new bottles rarely (about every five minutes).
