# Android GamePad (experimental)

An Android phone as the Wii U GamePad for Wind Waker HD running on another computer. It is a Java port
of the iPhone client and speaks the same protocol; see [ios/README.md](../ios/README.md) for how the
game side is switched on and how the protocol works. This is not the game itself (that is `android/`).

## Build and install

Needs the Android SDK (platform 36, build-tools 35.0.0) and JDK 17 or newer (built with 21).

```sh
cd android-gamepad
./gradlew test assembleDebug
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

Gradle checks every download against `gradle/verification-metadata.xml` (sha256). After a dependency or
plugin change, run `./gradlew --write-verification-metadata sha256 test assembleDebug assembleRelease
lintDebug` with an empty Gradle cache, then add the new aapt2 version's `-linux.jar` and `-windows.jar` by
hand (a build records only its own platform's; CI runs on Linux).

## Connect

1. Turn the GamePad on in the game on the computer (ios/README.md, *Use it*, step 1; step 2 for gyro
   aiming).
2. On the phone, on the same network: enter the computer's address (`192.168.1.20`, `pc.local`, or
   either with `:port`; the default port is 26770) and tap **Connect**. The address is remembered.
   On a computer with several addresses (Wi-Fi and Ethernet), use the one it answers the phone from.
   If nothing answers within 5 seconds, or the connection fails, the app says what to check and offers
   **Retry**.
3. The first time, type the 6-digit code the computer shows (it goes as soon as the sixth digit is
   in). The phone keeps the computer's token and connects by itself after that.
4. Play with a controller attached to the phone or with the on-screen pad. Back opens a menu: **Resume**,
   **Settings** and **Disconnect**, which asks first and then gives the GamePad back to the computer.
   Leaving the app keeps the session for 30 seconds, with a notification and without the picture, sound or
   rumble (the computer plays the GamePad speaker meanwhile): back within that, play goes on; later, the
   computer has the GamePad back and the phone connects again by itself on return.

## What works

- Pairing, the Hello / Welcome session with keepalive and reconnect, input at 125 Hz and at once on a
  change, but never two packets within 4 ms (a dragged stick changes on every touch event), ping. While
  connected the phone keeps Wi-Fi in its low-latency mode (a little more battery).
- A controller attached to the phone (buttons by position, sticks, triggers, d-pad and hat), sent to
  the game with face names `Button A`..`Button Y` so its prompts and by-label bindings follow it.
- An on-screen pad laid out as a Wii U GamePad in the picture's side bars, so the middle of the picture
  stays clear: L over ZL, the left stick, - and the d-pad down the left; R over ZR, A B X Y (A on the
  right, B at the bottom), + and the right stick down the right. The shoulders start below the game's
  button prompts in the picture's top-right corner, and the right stick sits in the bottom-right corner,
  clear of the item screen's last slot. It looks like the game app's touch controls (`android/`, whose
  layout model it shares). It keeps off the edges the system always takes (the hidden bars' swipe edges)
  and the camera cutout, as far in on both sides, and takes the back gesture's edges for its controls.
  Every control is drawn a little inside the screen's edges, which a curved screen bends.
  Its touch areas are larger than the drawn controls.
- A controller attached to the phone hides the on-screen pad, and the top bar says so; the pad comes back
  when the controller goes, when you touch outside the picture, or from **Settings > On-screen pad**.
- The GamePad picture: H.264 decoded in hardware (MediaCodec) and shown as each frame arrives, in the
  GamePad's shape and as large as the screen allows, with the on-screen pad drawn over it. A lost piece
  drops frames until the next keyframe, which the phone asks for (as the iPhone does; ios/README.md).
  **Picture off** stops the stream. **Settings > Zoom in** enlarges the picture and narrows the side
  bars, cutting off at most 3.5 % of it at each edge (top and bottom on a wide phone) so the game's
  prompts in its corners stay in sight; the touch screen still maps to the whole GamePad screen.
- **Settings > GamePad sound** (on by default): the GamePad speaker plays on the phone, through a 40 ms
  jitter buffer and a low-latency output, and the game then plays only the TV mix itself, as a Wii U
  does. Off, the computer plays the GamePad speaker's sound too.
- **Settings > Rumble** (on by default): the GamePad's motor, on the attached controller's vibrator when
  it has one, else on the phone's, at the game's strength where the vibrator can vary it. A strength the
  game stops refreshing stops after 250 ms, as on the iPhone.
- **Settings > Gyro aiming** (on by default; greyed out on a phone without a gyroscope and accelerometer):
  the phone's motion at 100 Hz, as the iPhone sends it, for the game's GamePad aiming once the computer's
  gyro source is **Device gyro (phone/tablet)** (ios/README.md, *Use it*, step 2). It stops while the app
  is away.
- **Settings > Haptic feedback**: a short tick on each button press (on by default; the phone's own
  touch feedback setting applies too).
- The GamePad touch screen: a finger that lands on the picture but on no pad control touches the game's
  screen there; dragged off the picture it stays at the edge.

## Next

The game's text prompts, the boot image, finding games over NSD, and a latency readout.

Tests: `ProtocolTest` checks the packets against the same reference bytes as the iPhone's
`ProtocolTests.swift` and `VideoTests.swift`; `FrameAssemblerTest` is `VideoTests.swift`'s frame cases;
`H264Test` covers the AVCC to Annex-B step; `FrameQueueTest` the frames handed to the decoder's thread;
`SpeakerTest` is `SpeakerTests.swift` (audio packets and the jitter buffer); `RumblePlayerTest` the
motor's rules from `Haptics.swift`; `SamplesTest` the latency log's percentiles; `RejoinTest` the grace
period on leaving the app; `MotionReaderTest` which motion samples go out; `ManifestTest` the manifest
switches the code relies on; `MessagesTest` what a failure or pairing says; `GamePadLinkTest` runs the
link against a fake game over loopback; `PadControlsTest` and `PictureViewTest` the pad's layout, touch
areas and zoom. The game app's `TouchLayout`, `TouchPresets` and `TouchStick` are compiled from `android/`
(see `app/build.gradle`) and `SharedTouchTest` runs their checks from `tools/android`.
