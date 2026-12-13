# aitd

A reimplementation of the Alone in the Dark engine in C99. It runs these
games from their original data files:

| Game | Data folder |
|---|---|
| Alone in the Dark (1992) | `data/INDARK` |
| Jack in the Dark (1993) | `data/JACK` |
| Alone in the Dark 2 (1993) | `data/INDARK2` |
| Alone in the Dark 3 (1994) | `data/INDARK3` |
| Time Gate: Knight's Chase, DOS (1995) | `data/TIMEGATE` |
| Time Gate: Knight's Chase, Windows (1996) | `data/KNIGHTS` |

| | | |
|---|---|---|
| ![Alone in the Dark](docs/screenshots/aitd1.png) | ![Jack in the Dark](docs/screenshots/jack.png) | ![Alone in the Dark 2](docs/screenshots/aitd2.png) |
| Alone in the Dark | Jack in the Dark | Alone in the Dark 2 |
| ![Alone in the Dark 3](docs/screenshots/aitd3.png) | ![Time Gate, DOS](docs/screenshots/timegate.png) | ![Time Gate, Windows](docs/screenshots/knights.png) |
| Alone in the Dark 3 | Time Gate, DOS | Time Gate, Windows (640 x 400) |

The base is `WAITD3.EXE`, the Windows build of Alone in the Dark 3. Each
function comes from its disassembly, and the C code names the original
address in a comment. The other titles add their own differences on top:
`TG320.EX_` and `TG640.EX_` for Windows Time Gate, `TIMEGATE.EXE` for DOS
Time Gate, and the data files for the parts that no executable here
covers. No code from other projects is used.

The repository has no game data and no part of the original programs.
You need your own copy of each game.

## Platforms

The engine is plain C99. Each platform has a small backend in
`src/platforms/` and its own notes:

| Platform | Build | Notes | Tested |
|---|---|---|---|
| macOS | `make` | AppKit, CoreGraphics, AudioToolbox | yes |
| Linux, Steam Deck | `make linux` | [platforms/linux](platforms/linux/README.md) | under Xvfb |
| Windows 7 and later | `make windows` | [platforms/windows](platforms/windows/README.md) | under Wine |
| Windows 95 and 98 | `make win9x` | [platforms/win9x](platforms/win9x/README.md) | under Wine |
| MS-DOS | `make dos` | [platforms/dos](platforms/dos/README.md) | in DOSBox-X |
| Web browsers | `make web` | [platforms/web](platforms/web/README.md) | in Chrome |
| PlayStation Portable | `make psp` | [platforms/psp](platforms/psp/README.md) | in PPSSPP |
| PlayStation Vita | `make vita` | [platforms/vita](platforms/vita/README.md) | builds only |
| Android | `make android` | [platforms/android](platforms/android/README.md) | on a device |
| iOS, iPadOS | `make ios` | [platforms/ios](platforms/ios/README.md) | builds only |

`make dist` builds every platform whose toolchain is installed and puts
one zip per platform in `dist/`, named `aitd-<platform>-<version>.zip`.
The version is in the `VERSION` file, and [CHANGELOG.md](CHANGELOG.md)
lists the changes of each version. A tag `v<version>` on GitHub builds
all platforms and publishes them as a release.

## Build on macOS

You need the Xcode command line tools.

```sh
make
```

The build writes the `aitd` executable to the repository root.

## Add the game data

Copy the installed files of each game into its data folder. File names
stay in upper case, as on the original disks.

```
data/INDARK/    LISTBOD2.PAK, ETAGE00.PAK, ...
data/INDARK3/   AN1.PAK, ...
data/KNIGHTS/   the Windows install, with its 320/ and 640/ folders
```

The engine detects the game from a file that only that game has:
`LISTBOD2.PAK`, `PERE.PAK`, `MER.PAK`, `AN1.PAK` or `PURSUIT.PAK`. A
`640/` folder marks the Windows build of Time Gate.

If you have the Windows Alone in the Dark 3, also copy `WAITD3.EXE` into
`data/INDARK3`. The patterned polygon fill reads its noise from that
file. Without it, the engine uses its own noise and the pattern differs.

Instead of the files, you can give the engine a BIN/CUE image of the
game CD. Put the `.cue` and its `.bin` files in the game's data folder,
or point `AITD_DATA_DIR` at the `.cue` file. The folder that holds the
image is the data folder: the engine copies each game file out of the
image into that folder the first time it needs it, and the saves go
there too. It plays the CD music straight from the audio tracks.

```sh
AITD_DATA_DIR=~/Games/ALONE.cue ./aitd
```

The image works as the installation. The game's own installer copied
part of the CD to the hard disk and read the rest, with the music and
speech, from the CD. Here the engine copies each file next to the image
the first time it is needed, and keeps reading audio from the image. To copy every game
file at once, run the `install` stage:

```sh
AITD_DATA_DIR=~/Games/AITD3.cue ./aitd --stage=install
```

When a data folder holds both the installed files and a `.cue`, the
engine reads the files from the folder and only the missing files and
the audio from the image, like a game installed with its CD in the
drive.

The DOS release of Alone in the Dark 3 (floors in `ETAGE` files) runs
from its CD image as well as the Windows release.

The engine reads MODE1 and MODE2 data tracks (2048 or 2352 byte
sectors) and audio tracks in BINARY, MOTOROLA, WAVE, Ogg Vorbis or MP3
files.
It does not read MDX, MDS or CCD images. Convert those to BIN/CUE first.
A file that the sheet names but that is missing only silences its own
tracks.

### The GOG releases

Copy the game's folder from the GOG installation into the data folder
(`data/INDARK`, `data/INDARK3`) as it is.

Alone in the Dark 3 from GOG keeps its music as Ogg Vorbis files in a
`MUSIC` folder. The engine plays them from there:

```
data/INDARK3/   the installed files, AN1.PAK, ...
                MUSIC/Track02.ogg, MUSIC/Track03.ogg, ...
```

A GOG folder that has `game.ins` and `game.gog` is a CD image: the
engine opens `game.ins` like a `.cue` sheet (a `.cue` in the same folder
comes first). The sheet's file names may use backslashes and any case.
Its audio tracks may be Ogg Vorbis or MP3 files. Without `game.gog` the
engine reads the installed files and still plays the music. Ogg Vorbis
files at another rate than 44.1 kHz are converted as they play.

Without an image, the CD releases of Alone in the Dark, Alone in the
Dark 2 and Alone in the Dark 3 play their music from ripped tracks. Rip
the audio tracks into the data folder, or into a `music` folder in it,
as `track02.ogg`, `track03.ogg` and so on, numbered as on the CD. Every
platform plays `.ogg`, `.mp3` and `.wav` files. macOS also plays `.m4a`
and `.aiff` files. Without the tracks, Alone in the Dark 1 and 2 play
the AdLib music of `LISTMUS.PAK`, as their floppy releases do (Alone in
the Dark 1 has fewer AdLib tunes than CD tracks), and Alone in the Dark 3,
which has no AdLib music, plays none. The CD release of Alone in the
Dark 2 also reads some documents aloud from its tracks.

## Run

```sh
make run-aitd1      # also run-jack, run-aitd2, run-aitd3, run-timegate, run-knights
make run-knights RES=320
```

To start a game without the menus, use the `game` stage:

```sh
make run-aitd1 ARGS=--stage=game
```

The window is 640 x 480, and the picture fills it at a 4:3 ratio as on a
DOS screen. To make it larger, set `AITD_WINDOW_SCALE=2`.

## Language

The engine uses English text when the game has it: `ENGLISH.PAK`,
`TEXTES.PAK` or `USA.PAK`, in the data folder or in the CD image. To pick
another language, set `AITD_LANG` to the name of the text file without
`.PAK`:

```sh
AITD_LANG=FRANCAIS make run-aitd1
```

## Controls

| Key | Action |
|---|---|
| Arrow keys | Walk and turn. Press Up twice, or hold Shift with Up, to run. |
| Space | Use the selected action (fight, open, push, and others) |
| Enter or I | Inventory |
| Tab | Map (Alone in the Dark 3) |
| Esc | Options menu: save, load, quit |
| P | Pause |
| S | Sound on or off |
| ; | Music on or off |
| F10 | Open or close the [editor](#editor) |

The number row chooses an action without opening the inventory. This is
an addition: the original games have no such keys. The keys follow the
order of the action list in the inventory:

| Key | Action |
|---|---|
| 1 | Use |
| 2 | Eat/Drink |
| 3 | Read |
| 4 | Reload |
| 5 | Fight |
| 6 | Jump (Tear in Alone in the Dark 2) |
| 7 | Open/Search |
| 8 | Close |
| 9 | Push |
| 0 | Throw |
| - | Drop/Put |

The object in your hand takes the action if it offers it. If it does
not, the first object in the inventory that offers it takes it. The
action's name shows at the foot of the screen. The result is the same as
a choice in the inventory: some actions happen at once, such as drinking
a flask, and others, such as Fight, Open/Search and Push, become the
action that Space does. A key does nothing when no object you carry
offers that action.

## Editor

F10 opens the editor over the main menu or the game. F10 or Esc goes
back to where you were. The game's clock stops while the editor is open.
Tab goes to the next viewer, and the keys 1 to 9 choose one of the first
nine.

| | |
|---|---|
| ![The Game viewer](docs/screenshots/editor-game.png) | ![The Life viewer](docs/screenshots/editor-life.png) |
| Game: the running game, its actors and the floor plan | Life: a life script as a listing |
| ![The Images viewer](docs/screenshots/editor-images.png) | ![The Cameras viewer](docs/screenshots/editor-cameras.png) |
| Images: the pictures of `ITD_RESS.PAK` | Cameras: a camera of a project and its preview |

These viewers show the data of the game that runs:

| Viewer | What it shows |
|---|---|
| Game | The game picture with the actors' boxes, the selected actor's values, which you can change, and the floor plan. F5 runs or stops the game, and F6 runs one frame. |
| Images | The pictures and palettes of `ITD_RESS.PAK` |
| Models | The models of `LISTBODY.PAK`. Page Up and Page Down, or `[` and `]`, play the animations of `LISTANIM.PAK` on them. |
| Font | The font |
| Texts | The text table. A changed text is saved to the `edits` folder in the data folder, which the engine reads first. |
| Life | The life scripts of `LISTLIFE.PAK` as listings. Enter goes to the script of the next object in the room, and a bar marks the lines that ran the last time the script ran. |
| Vars | The game variables and flags, at their current values. Click a value to change it. |

These viewers make a game of your own, a project. In one of the original
games they show only a note. [docs/projects.md](docs/projects.md)
explains projects.

| Viewer | What you change |
|---|---|
| Rooms | The collision boxes and zones of each room, seen from above |
| Cameras | The position and angle of each camera, with its picture |
| Masks | The parts of a camera picture that are drawn again over the actors |
| Objects | Every field of each object, and its place on the floor |
| Tracks | The paths that objects walk |
| Sounds | The sounds and the music |
| Check | Finds the errors in a project before you build it |

"Build and play" saves the project, builds it and plays it in the Game
viewer. The editor is in `src/editor/`.

## Check every game

```sh
make check
```

`make check` runs each game unattended for 300 frames and prints `ok` or
the exit status per game. Set `FRAMES` and
`TIMEOUT` to change the length.

The engine also reads environment variables that script input, dump
frames, move the player and trace state. `NOTES.md` lists them under
"Harness".

## Documentation

- [docs/engine.md](docs/engine.md) explains how the engine is put
  together: the frame loop, the world, rendering, scripts, sound and the
  per-game profiles.
- [docs/formats.md](docs/formats.md) describes the data files: PAK
  containers, floors, cameras, masks, bodies, animations, objects,
  sprites, text, saves, music and films.
- [docs/scripting.md](docs/scripting.md) explains life scripts and tracks
  and lists every opcode and variable.
- [NOTES.md](NOTES.md) is the reverse engineering reference: addresses,
  file formats and the differences between the games.

## License

The engine source is licensed under the GNU General Public License,
version 3 or any later version. See [LICENSE](LICENSE).

The license covers this code only. The games, their data files and their
executables stay the property of their owners, and the repository
contains none of them.

## Layout

```
src/        the engine (C99) and the macOS platform layer
tools/      data checkers and the scripts that sync names into IDA
data/       game data, not in the repository
ida/        IDA database, not in the repository
```
