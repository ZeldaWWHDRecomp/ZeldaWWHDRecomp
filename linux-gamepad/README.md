# Linux GamePad (experimental)

A Linux handheld (ROG Ally and other handhelds with InputPlumber, or any Linux PC with a gamepad) as the Wii U
GamePad for Wind Waker HD running on another computer (issue #1082). It speaks the protocol of the iPhone and
Android apps and builds `runtime/src/remote_pad/protocol.cpp` as it is; see [ios/README.md](../ios/README.md)
for how the game side is switched on.

This version sends the controls, the GamePad touch screen and the gyro, shows the GamePad picture and plays
the GamePad speaker. Rumble and the keyboard come later.

## Build

Needs CMake, a C++20 compiler and SDL3 (with its headers); for the picture, FFmpeg's headers (libavcodec,
libavutil) at build time. On its own:

```sh
cmake -S linux-gamepad -B build/gp && cmake --build build/gp && ctest --test-dir build/gp
```

The game's own build includes it on Linux (`WWHD_GAMEPAD_CLIENT`, on by default only there), so its tests run with
the game's.

## Use

1. Turn the GamePad on in the game on the computer (ios/README.md, *Use it*, step 1; step 2 for gyro aiming).
2. `build/gp/wwhd-gamepad HOST` (or `HOST:PORT`; the default port is 26770). It opens full screen;
   `--windowed` opens a window, and `--no-sound` leaves the GamePad speaker on the computer.
3. The first time, type the 6-digit code the computer shows on the number pad (or the keyboard). The
   device keeps the computer's token in `$XDG_CONFIG_HOME/wwhd-gamepad/pairing` (`~/.config` when that is
   unset), readable by you alone, and connects by itself after that.

In Steam's Game Mode, add `wwhd-gamepad` as a non-Steam game with the computer's address as its launch
option, and close it with Steam's Exit game: no key quits, as Steam's desktop layout types Escape for B.

## The picture

The game (macOS or Linux; ios/README.md says what the Linux game needs) sends the GamePad screen as H.264. The app decodes it with the system's FFmpeg, loaded when it starts
(libavcodec of the major version it was built against, by its versioned name): without it the app works,
only without the picture, and says so. Software decoding, one frame at a time. Every 5 s it prints the frame
rate, how long a frame took to decode after its last piece, and how old a picture is when the window takes
it (the computer's clock from the pings' answers). On a ROG Ally X against the Mac game over Wi-Fi: 60 fps,
4 ms to decode (p50; p95 5 ms), 15 ms old (p50; p95 20 ms).

## Sound

The GamePad speaker plays on the device, through its default sound output (SDL), and the computer plays the TV
sound alone, as a Wii U does: the GamePad's own sounds, and all of it in Off-TV Play. As the phone apps, it
waits for 40 ms of sound before playing, plays silence and fills up again when the sound runs out, and drops
the oldest down to 40 ms when more than 120 ms piles up. Without a sound output the app asks for none, so the
computer keeps the GamePad speaker, and says why. Every 5 s it prints what was played, how often the sound ran
out or was cut back, and how much was waiting. On a ROG Ally X over Wi-Fi: no gaps or cuts in 90 s, 41 to 47 ms
waiting.

## Controls

- **A handheld with InputPlumber** (the ROG Ally X on CachyOS with InputPlumber 0.86, as tested): InputPlumber shows its controls as a
  virtual Valve controller, 28DE:12FD, sending the Steam Deck's report, which SDL does not open. The app reads
  it itself: the buttons by position, sticks, triggers, and the gyro and accelerometer (its y axis is the
  other way round for both, and turned back; InputPlumber changed this device's motion axes in 0.82 and 0.86, so
  other versions are untested). If the device goes away (InputPlumber restarting), its controls are let go and it
  is looked for again every second. The Command Center button is the GamePad's Home.
- **Any other gamepad** through SDL, without gyro. On a Steam Deck, or a handheld run by Handheld Daemon (as on
  Bazzite), the controls would come this way (not tried yet), so without gyro for now.
- **Touch:** the GamePad screen area, kept at the picture's shape; the first finger is the GamePad's touch.

The link is not encrypted (runtime/src/remote_pad/pairing.h, issue #500): use it on your own network.

## Tests

`gamepad_core` (addresses, text from the network, the pairing file and its refusals, the Steam Deck report,
the controls merged, the screen layout), `gamepad_link` (the link against the game's own server over
loopback: connecting, input, pairing with a wrong code first, losing the game, the picture's frames and
keyframe requests, the computer's clock, the speaker's sound, and a fake game sending what a real one never would),
`gamepad_video` (pieces into frames, iOS's VideoTests.swift cases among them, AVCC into Annex B, the queue),
`gamepad_decoder` (a real H.264 stream; skipped in a build without FFmpeg's headers), `gamepad_sound` (the
jitter buffer, Android's SpeakerTest.java cases among them) and `gamepad_speaker` (through SDL's disk output:
every played frame reaches it as sent; built with SDL3).
