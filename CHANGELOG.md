# Changelog

All notable changes to this project are listed here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the project
uses [semantic versioning](https://semver.org/). The version of a build is
in the `VERSION` file, and `aitd --version` prints it.

## [Unreleased]

## [0.7.3] - 2026-12-13

### Fixed
- Jack in the Dark opens its in-game menu again, and saving and loading
  work. The menu opened on a black screen since Jack started without a
  title menu. Reported and first fixed by BigEvilXIII.
- Blood asked for by a script when no actor hit (in the opening of Alone
  in the Dark 2) no longer reads outside the actor table.

## [0.7.2] - 2026-12-08

### Added
- The CD release of Alone in the Dark 2 plays its music from the CD
  audio tracks, from a disc image or from ripped `.ogg`, `.mp3` or `.wav`
  tracks, and reads the documents aloud that the CD voices. The track of
  each tune and of each page comes from the game's own tables. Without
  the tracks the game plays the AdLib music as before.
- `AITD_LIFE=all` with `--stage=life-text` prints every life script.

### Changed
- The CD release of Alone in the Dark without its audio tracks plays the
  AdLib music of `LISTMUS.PAK`, as the floppy release does, instead of
  none. Alone in the Dark 1 and 2 now pick their music the same way.

## [0.7.1] - 2026-12-08

### Fixed
- Alone in the Dark 3 from GOG plays its music. GOG keeps the tracks in
  a `MUSIC` folder (`MUSIC/Track02.ogg`), and the engine looked for them
  only next to the game files. Ripped tracks may now be in a `music`
  folder too.
- MP3 music plays on every platform, as the GOG release of Alone in the
  Dark has it. Only macOS and Windows played MP3 files, and a cue sheet
  that named one played noise. The engine now decodes MP3 itself, with
  minimp3, from a cue sheet or as ripped `track02.mp3` files.

## [0.7.0] - 2026-12-07

### Added
- The GOG release of Alone in the Dark 3 runs from its folder as GOG
  installs it. The engine opens its cue sheet, `game.ins`, like a `.cue`,
  and plays the music from its Ogg Vorbis files (`Track02.ogg` and so
  on). Without the data track's `game.gog` it reads the installed files
  and still plays the music.
- CD audio plays from Ogg Vorbis files on every platform: tracks that a
  cue sheet names, and ripped tracks named `track02.ogg` and so on. Files
  at another rate than 44.1 kHz are converted as they play.

### Changed
- A file that a cue sheet names but that is missing now silences only
  its own tracks. The whole image used to fail to open.
- A cue sheet may name its files with backslashes and in any case, as
  sheets written on Windows do.

### Fixed
- `AITD_DATA_DIR` set to a `.cue` with backslashes in its path, as on
  Windows, did not open the image.
- The DOS and Windows 95 and 98 builds compile and link again. The
  editor sources had initializers that Open Watcom does not accept, and
  the DOS build called `realpath`. `make dos` and `make win9x` also
  find the linker's system definitions without the Watcom tools on PATH.

## [0.6.1] - 2026-12-06

### Added
- The releases include the Android APK, built in CI. It is signed with
  the release key from the repository's secrets when they are set.

## [0.6.0] - 2026-12-06

### Added
- Android: `make android` builds one APK for every game, with a game
  chooser like the Vita's, gamepad and keyboard input and AAudio sound.
  `make android-install` and `make android-data` put the APK and the
  games on a connected device.

### Fixed
- Building a project no longer risks overflowing the buffer that takes
  the project folder's full path on Linux.

## [0.5.0] - 2026-12-03

### Added
- The editor (F10) has its own 640 x 480 screen on macOS, Linux, Windows
  and the web, and works with the mouse: click the tabs and lists, scroll
  with the wheel, drag a model to turn it. Each viewer shows a picture or
  model at the game's 4:3 shape beside its list. The text viewer can
  search. The editor no longer opens on DOS, PSP, Vita and iOS.
- The editor's Game viewer shows the game as it plays: F5 runs or stops
  it under the editor and F6 steps it one frame. Actor boxes and the
  room's collision boxes and zones are drawn over the picture, a map
  shows the floor from above, and the selected object's position, angle,
  life script and animation can be changed. The Vars viewer shows and
  changes the script and game variables and lights the ones that changed.
- Writers for the containers, rooms, cameras, objects, variables, text
  tables and life scripts. `make check` now also reads every file they
  cover in each game, writes it back and checks that the bytes match.
  Life scripts have a text form that assembles back to the same script.
- The editor's text viewer changes a text and saves it into an `edits`
  folder in the data folder (or `AITD_EDIT_DIR`). The game reads files
  from that folder before its own.
- Games of your own: `make project PROJECT=mygame` makes a game from a
  starter kit, a room with a figure you walk around, made by the engine
  itself; `make play PROJECT=mygame` builds and plays it. The rooms,
  objects, texts and scripts are text files. See `docs/projects.md`.
- The editor's Rooms tab changes a project's collision boxes and zones
  from above, saves them to the project, and builds and reloads the room
  in the running game.
- The editor's Cameras tab places and aims a project's cameras, shows
  each one's background as it changes, and sets the rooms it shows and
  the zone in each room that picks it.
- Pictures of your own for a project's backgrounds: the pack step reads
  `backgrounds/NN_MM.png` and fits it into the camera's palette around
  the figures' colours. The Cameras tab exports the drawn background to
  paint over and shows the picture with the room's boxes over it.
- Painted masks: the editor's Masks tab paints what a camera's picture
  draws again over an actor in a zone, for pillars, doors and anything
  else the drawn boxes do not hide.
- The editor's Objects tab changes a project's objects and their names,
  places them on the floor, and starts the game again with them. The
  tabs show names only, to fit them all.
- In a project, the editor's Life tab edits the life scripts as text,
  checks each change, and builds them into the running game.
- Tracks have a text form, checked against every track of the six games,
  and the editor's Tracks tab moves and adds their points on the floor.
  A new project's guard walks one. The kit's figure now walks towards -z,
  the engine's forward, so tracks steer it right.
- A project's texts are edited in the Texts tab, and its font can be its
  own: font.png, painted in any program or pixel by pixel in the Font
  tab, built into the game's font.
- Sounds and music of a project's own: WAVE files, made mono 8 bit by
  the pack step, and MIDI files, played by the host's synthesizer. A new
  project has a step sound on its walk and a short tune, and the
  editor's Sounds tab lists and plays them.
- Static bodies from OBJ files, coloured in the figures' colours, and in
  a project the editor's Models tab edits animations key frame by key
  frame, bone by bone.
- Build and play now plays the game straight away. `make project-check`
  and the editor's Check tab list what a project's objects and scripts
  name and the project does not have, scripts that do not assemble, and
  rooms no camera shows or no link reaches.
- A project's in-game menu (Escape) has a panel and its texts, and its
  Quit ends the program. Deleting a camera in the editor renumbers the
  pictures and masks of the cameras after it.
- A project has a title menu (new game, load, quit) and a working
  inventory, both in a window frame the kit draws. A new project has
  their texts, and the check warns when one is missing. Quit in the
  in-game menu goes back to the title menu.
- A project's OBJ bodies can have bones (`# aitd bone` lines and
  groups), which makes them animated bodies. In the editor, New anim
  makes a standing frame for a body whose bones the animation does not
  fit, and the check reports an animation played on a body with another
  number of bones, and an OBJ file that does not import.
- Life scripts as text show an IF as a block closed by ENDIF, with ELSE
  where the original jumps past one, and a project's scripts can be
  written that way. The editor colours scripts and tracks, and shows the
  track that goes with a life script beside it, for a project and for
  the shipped games.
- The Rooms tab makes a new room beside the selected one, on any of its
  four sides. The new room has four walls, a door through the wall it
  shares with the old room, a room link on each side of the door and a
  camera of its own. The tab also changes a room's position and shows
  the floor's other rooms round the selected one.

### Changed
- The Vita build is one package, `aitd.vpk`, for every game. It lists the
  games it finds in the folders of `ux0:data/aitd` and plays the one you
  choose. The six per-game packages and their title IDs AITD00002 to
  AITD00006 are gone; delete those bubbles and keep each game's data folder.
  The LiveArea art is the Alone in the Dark art in `platforms/vita/sce_sys`.
- The Models tab of a project lists only the animations that fit the
  selected body, those with as many bones as it has.
- The engine keeps the last four PAK containers open between loads, in
  place of opening a container and reading its directory for every
  entry. A camera change in Time Gate used to open the same file a
  dozen times; this matters most on the Vita's memory card.

### Fixed
- Opening the inventory in the DOS release of Alone in the Dark 3 crashed.
  The frames were drawn as HYB sprites, but that release keeps them as
  sprites with 16 bit offsets. Its documents no longer draw HYB arrows
  from that bank either.

## [0.4.1] - 2026-11-03

### Changed
- The Vita packages carry their own LiveArea art, from `platforms/vita/sce_sys/<GAME>`,
  in place of the art `make art` makes from the game data. The art of Jack in
  the Dark and of the Time Gate icons is unchanged.

## [0.4.0] - 2026-11-02

### Added
- An editor, opened with F10 over the main menu or the game, with viewers
  for the pictures, the models, the font, the texts and the life scripts
  of the running game, and the animations played on the models. F10 or
  Esc goes back to where you were. The life
  listing shows the variables' current values, the objects that run the
  script, and the lines it ran last. `--stage=life-check` lists every
  script of a game and fails on any that does not list to its end.
- Hold Shift with Up to run, as well as pressing Up twice.
- The DOS Time Gate's sound card setup screen, from the setup icon of the
  menu: DIGITAL and MIDI switch the sound effects and the music, and play
  the test sound and tune.
- Time Gate plays its samples on ten channels at once, each with its own
  volume, including the lists of samples some rooms play in turn and the
  sounds that fade with distance from the camera.
- PAK containers packed with methods 2 and 3 can be read.
- The harness spawns an effect at the player with `AITD_SPECIAL=frame,type`,
  `h` in `AITD_INPUT` holds Shift, `f` presses F10, and `AITD_LOAD=dir,slot` starts the
  game stage from a saved game.

### Fixed
- Time Gate: the guard who comes to Ben at the tool box walks round the
  counter and reaches him, so the game goes on instead of freezing. Guards
  that follow Ben take routes round obstacles.
- Alone in the Dark 1: WATER no longer runs its operand as the next
  instruction, and the actors are cut at the water line while it is on.
  Tracks set the actors' walk, run and stand speeds.
- Alone in the Dark 1, 2 and Jack in the Dark draw the coloured circles of
  the dust cloud an actor leaves when it dies.
- The save and load screens of Alone in the Dark 1, 2 and Jack in the Dark
  are laid out as in Alone in the Dark 1 and show the picture of the
  selected save.
- The car of the Alone in the Dark 1 intro no longer circles for ever when
  the game runs at a low frame rate (seen on the Vita).
- Time Gate stops the music for a new game and for the intro films of the
  menu, and starts the game's tune again when the game's menu closes (the
  DOS menu is silent, the Windows one plays the menu tune). Saving from
  that menu goes back to the game.
- Time Gate no longer shows the scene in the inventory's colours for a
  moment when the inventory opens.
- Time Gate's menu comes back in its own colours after the cinematic
  option.
- The DOS Time Gate's menu has the original's eight icons and fades in on
  the medallion alone. Its
  sound icon opens the original volume screen, with a music and a sound
  bar. Music played from data (AdLib, MIDI, HMP) can now be switched off
  with ; as well.
- Time Gate's save and load screens are the original's turning wooden
  drum, with the picture of each saved game on a face. Saves made from the
  game's menu now keep a picture.

## [0.3.0] - 2026-10-25

### Added
- `make art` makes PSP and Vita icons and backgrounds from the pictures in
  your own game data (`aitd --stage=pictures` dumps them). The Vita
  packages get an icon, a LiveArea background and a start-up image, and
  the PSP builds one EBOOT per game with its own title, icon and
  background.
- `aitd --stage=pictures` writes every full screen picture of a game's
  `ITD_RESS.PAK` as a PPM file.

### Changed
- `make dist` packs the PSP build as one folder per game, ready to copy
  to `PSP/GAME/`.

## [0.2.0] - 2026-10-23

### Added
- Builds for Linux (also the Steam Deck), Windows 7 and later, Windows 95
  and 98, MS-DOS, web browsers, the PlayStation Portable, the PlayStation
  Vita, and iOS and iPadOS. Each has its notes in `platforms/<name>/`.
  The Vita and iOS builds compile but have not run yet.
- `make dist` packages every platform whose toolchain is installed as
  `dist/aitd-<platform>-<version>.zip`, and a GitHub workflow builds all
  of them on each push and publishes a release for each `v` tag.
- Time Gate music on hosts without a system MIDI synthesizer, played with
  TinySoundFont from a General MIDI soundfont (`.sf2`) that you provide.
  `AITD_SOUNDFONT` names the file; otherwise the engine looks in the data
  folder and the usual system folders.
- One gamepad layout for every platform: the D-pad or left stick walks,
  A does the action, X opens the inventory, B and Start go back, Y opens
  the map, and L and R step through the actions.
- Ripped CD tracks can be WAV files (`track02.wav`) on every platform.
- `aitd.env` in the program's folder sets `AITD_*` variables on hosts
  without an environment (the consoles). `AITD_NO_SOUND` and
  `AITD_NO_CD` do what `-s` and `-c` do.
- `VERSION` file, this changelog and `aitd --version`.

### Changed
- The program is now called `aitd` instead of `aitd3`.
- The engine no longer needs zlib. Its own inflate decodes PAK method 4
  and gives the same bytes as zlib on every entry of the six games.
- CD audio streams from the disc image or the WAV file instead of loading
  whole tracks, which took up to 80 MB.
- The AdLib synthesizer runs in single precision with tables, fast enough
  for the PSP. Its output correlates 0.9991 with the previous version.
- The platform layer is split into shared code (`src/platforms/common.c`,
  `mixer.c`) and one small backend per host. `src/platforms/backend.h`
  lists what a new host needs. The source list is in `sources.mk`.

## [0.1.0] - 2026-10-23

The first version. It runs all six games from their original data on
macOS.

### Added
- The engine of Alone in the Dark 3 for Windows (`WAITD3.EXE`), rebuilt
  function by function, with per-game profiles for Alone in the Dark 1,
  Jack in the Dark, Alone in the Dark 2 and 3, and the DOS and Windows
  builds of Time Gate: Knight's Chase.
- PAK containers with stored, implode and deflate entries; floors,
  cameras, masks, bodies, animations, life scripts and tracks of every
  game.
- Rendering: masks, patterned and textured polygons, Gouraud shading and
  the Time Gate light planes.
- Menus, inventories, documents, saves, the map, cut scenes, Smacker
  and MUX films.
- Sound: samples, AdLib music on an OPL2 emulator, HMP and MIDI music,
  CD audio, and the speech of the CD release of Alone in the Dark 1.
- BIN/CUE disc images as the installation, with CD audio played from the
  image.
- Number row keys that choose an action without opening the inventory.
- A harness that drives the engine from environment variables, and
  `make check`, which runs every game unattended.
