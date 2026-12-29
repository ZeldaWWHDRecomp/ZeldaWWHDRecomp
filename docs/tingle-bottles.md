# Tingle Bottles through a server

Miiverse is gone, so the port can send Tingle Bottles through a server that somebody runs themselves. It is **off
until you join one**. No server address is built in and there is no list of servers: you type the address the host
gave you.

**Status: not usable yet.** In a macOS test run the game fetched bottles from a local server, one was picked up,
and the BOTTLES tab listed it with its picture. The sender's name and the message text are blank: the game draws
them with the console's shared font, which the port does not have. Sending has not been tried in the game.

> This server is run independently, not by the Wind Waker HD port project. Its operator is responsible for what is
> posted there and can see your IP address and what you send.

## Joining

Settings (Esc) > Bottles: type your name and the server's address (`name` or `name:port`, default port 7790), and
the join secret for a private server. Press "Join this server...", read the warning, then "I understand: contact
this server". Nothing is sent to the address before that. The server's name, contact and rules appear; "Join"
keeps its key. If the key ever differs, the game refuses to connect.

Desktop only (macOS, Windows, Linux). The Android build does not have it.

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

## Limits

No handwritten notes, comments or profile pages. The game asks for new bottles rarely (about every five minutes).
