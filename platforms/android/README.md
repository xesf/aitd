# Android

The Android build stretches the frame 4:3 into the middle of the screen,
plays sound through one AAudio stream and reads gamepads, the built-in
controls of Android handhelds, and keyboards. One APK holds every game.
It is a NativeActivity with no Java code, and needs Android 8.0 or later.

## Build

Install the Android SDK with an NDK, build-tools, a platform and CMake
(Android Studio's SDK Manager installs all of them), and a JDK. Set
`ANDROID_HOME` if the SDK is not in `~/Library/Android/sdk`, then:

```sh
make android
```

This writes `build/android/aitd.apk` for arm64-v8a, armeabi-v7a and
x86_64. Set `ABIS` to build fewer, for example
`ABIS=arm64-v8a make android`. Without a release key (see the top of
`build.sh`) the APK is signed with a debug key made in `build/android/`.

## Install

With the device connected and USB debugging on:

```sh
make android-install                 # the APK
make android-data                    # every folder of data/
make android-data GAMES="INDARK JACK"
```

With more than one device connected, name one with `ADB_SERIAL=<serial>`
(from `adb devices`).

The games go in the app's folder on shared storage,
`Android/data/io.github.xesf.aitd/files/`, each in its own folder. The
folder's name does not matter; the engine tells the games apart by their
files:

| Game | Suggested folder |
|---|---|
| Alone in the Dark | `INDARK` |
| Jack in the Dark | `JACK` |
| Alone in the Dark 2 | `INDARK2` |
| Alone in the Dark 3 | `INDARK3` |
| Time Gate: Knight's Chase (DOS) | `TIMEGATE` |
| Time Gate: Knight's Chase (Windows) | `KNIGHTS` |

The installed files and disc images (`.cue` and `.bin`) both work. When
the app finds one game it starts it. With several it lists them: Up and
Down choose, A plays, B quits. It remembers your last choice in
`last.txt`. Settings that other platforms take from `AITD_*` variables go
into `aitd.env` in the game's folder, one `NAME=VALUE` per line. For MIDI
music, put a soundfont (`.sf2`) in the game's folder.

To change game, quit and start the app again. The app's log is in
`adb logcat -s aitd`.

## Controls

| Button | Action |
|---|---|
| D-pad, left stick | Walk and turn |
| A | Do the selected action |
| B, Back | Back, options menu |
| X | Inventory |
| Y | Map (Alone in the Dark 3) |
| L1, R1 | Previous or next action |
| Start | Options menu |
| Select | Pause |

A keyboard works as on a PC.
