# Editor plan

This plan turns the runtime editor (`src/editor/`) into a tool that can
make a new game on this engine.

## Decisions

- **Base format: AITD3.** A new game uses the AITD3 profile as its base:
  deflate PAKs, HYB sprites, ETAGE floors. It is the engine's reference
  build and the most complete code path.
- **Platforms: desktop and web.** The editor needs the 640 x 480 mode,
  so it runs on macOS, Linux, Windows and web. On other hosts F10 does
  nothing.
- **Storage: project sources and a build step.** The editor edits source
  assets in a project folder. A pack step builds the PAKs from them. The
  editor never writes over a title's original files.

## Screen

The games draw at 320 x 200, or 640 x 400 in the Windows Time Gate build.
The editor switches the window to 640 x 480 and shows the game frame in a
view inside it:

```
0   ┌ tabs / menu ─────────────────────────────────────────────┐
12  │ game view 320×200 (1×)       │ inspector 320×200         │
212 ├──────────────────────────────┴───────────────────────────┤
    │ map / list / script panel 640×256                        │
468 ├ status / help ───────────────────────────────────────────┤
480 └──────────────────────────────────────────────────────────┘
```

A key toggles the game view to 2× (640 x 400), with the panels drawn over
it. The Time Gate 640 x 400 frame shows at 1×.

## Phase 0: 640 x 480 editor screen

Done (M1). Of the widgets, the tree, the modal dialog and the file
picker wait for the milestone that first needs them (M4).

- Add `platform_video_set_mode(width, height)` to `platform.h`. The
  backends drop a frame whose size is not the window's, so the mode must
  change before the editor presents. Implement it in `macos.m`,
  `linux.c`, `windows.c` and `web.c`. Other hosts return 0 and keep the
  current editor. 640 x 480 has square pixels, so the backend does not
  stretch it to 4:3.
- `editor_run` switches the mode, draws into its own 640 x 480 buffer,
  and restores the mode on exit, with the screen, palette and 3D view it
  restores today.
- The game keeps rendering into its own buffer at its own size. The
  editor copies that buffer into the game view at 1× or 2×. `g_scale` and
  the game code do not change.
- Mouse positions become framebuffer coordinates. `ed_ui` gets click,
  drag and wheel input.
- The screen stays 8 bit indexed in the game's palette.
  `ed_use_palette` already picks the nearest editor colours.
- `ed_ui` gets immediate-mode widgets: panel, button, check box, number
  field (drag or type), text field, drop-down list, tree, scrolling list
  with the mouse, modal dialog, file picker. A viewer gets a `mouse`
  callback and the rectangle it draws in.

## Phase 1: inspect the running game

Done (M2), in the Game and Vars viewers. The mask overlay and the rooms
a camera sees move to the camera and mask panels of Phase 4, which need
them most.

No data is saved in this phase.

- Map panel: a top-down view of the floor, with rooms, collision boxes,
  zones, cameras and their view, and actors.
- Inspector: select an actor to read and change its position, rotation,
  body, animation, life script, track and variables. Step one frame at a
  time while the game is stopped.
- Game view overlays: masks, zones, and the rooms the camera sees.
- A table of the game variables and flags.

## Phase 2: write data

Done (M3). `src/editor/writer.h` has a writer for each format, and
`--stage=roundtrip`, part of `make check`, reads every file a writer
covers, writes it back and compares the bytes, for all six titles:

- PAK containers, stored (method 0), each entry and, where every entry
  is stored, the whole file. The 16 unused bytes after each LISTTRAK
  entry are kept. Deflate waits for a need.
- Rooms, cameras and the floor blobs. The camera's lists (zones, masks,
  rectangles) are kept as bytes; the camera and mask panels of Phase 4
  will model them. The AITD3 SAL and CAM files of the Windows release are
  not in the test data: the DOS release keeps ETAGE blobs.
- `OBJETS.ITD`, `DEFINES.ITD`, `VARS.ITD`.
- Text tables, with what lies between the records.
- Life scripts, through a text form that holds every word
  (`life_text.c`, `--stage=life-text`). Every script of every title lists
  as instructions and assembles back to its bytes.

The editor saves into the edits folder (`AITD_EDIT_DIR`, else `edits` in
the data folder), which the engine searches first. The text viewer saves
a changed record there, after checking that the table writes back as it
was read.

## Phase 3: projects

Done (M4). `docs/projects.md` explains how to use it.

- A data folder with `PROJECT.INI` holds a project. The engine runs it as
  the DOS release of Alone in the Dark 3, the variant `make check` covers
  (ETAGE blobs, 1 bit font, 6 bit palettes), with the project's name and
  start room, and no intro, menu or music.
- A project is text: `project.ini`, `floorNN.txt`, `objects.txt`,
  `texts.txt` and life scripts in their text form. Bodies and animations
  are the engine's binary files for now.
- `--stage=new` makes a project from the starter kit, and `--stage=pack`
  builds it (`make project`, `make pack`, `make play`). These are engine
  stages, not a separate tool, because the pack step draws backgrounds
  with the engine's own renderer.
- The starter kit (`src/editor/kit.c`) makes, from nothing: a font from
  the editor's 8 x 8 font, a palette, a figure of seven boxes on seven
  bones with standing and walking animations, the camera angles that
  look at the room, and backgrounds drawn from the collision boxes, with
  masks for the boxes that can hide an actor.
- `make check` makes, packs and walks a new project.

The editor has no new-game command yet; the tree, dialog and file
picker it needs wait for the play-test loop of Phase 5, where the editor
works on a project.

## Phase 4: authoring panels

In this order:

1. Rooms: bounds, collision boxes, zones, links between rooms. Edit them
   in the map panel and with a handle in the game view. Done (M5) in the
   Rooms viewer, from above; handles in the game view are still to come.
2. Cameras: position, angles, focal length; a wireframe preview of the
   room from the camera; the rooms each camera sees. Done (M6) in the
   Cameras viewer, with the background itself as the preview and a zone
   per room that picks the camera.
3. Backgrounds: import a PNG and reduce it to the room palette, with the
   wireframe over it to line it up. A generated flat-shaded background
   lets a game be played before it has art. Done (M7): the pack step
   reads backgrounds/NN_MM.png, and the Cameras viewer previews it with
   the boxes as wires and exports the drawing to paint over.
4. Masks: paint them over the background and tie them to zones, with a
   live preview. Done (M8) in the Masks viewer: paint, erase or fill from
   a box, set the zone behind a box, and see the result with Build and
   play.
5. Objects: a table of flags, body, animation, life script, track and
   inventory text. Done (M9) in the Objects viewer, with the objects
   placed on the floor map; Build and play starts the game again.
6. Life scripts: the life viewer becomes a text editor with an assembler
   that uses the opcode names of `lifemap.c` and `docs/scripting.md`.
   `ed_life_check` validates the result. Done (M10) for projects: the
   text of life/NNN.life, assembled as it is typed, saved, built, and
   read again by the running game.
7. Tracks: a waypoint editor in the map panel. Done (M11): tracks have a
   text form that every track of the six games assembles back from, and
   the Tracks viewer edits it with the points on the floor map.
8. Texts and fonts. Done (M12): a project's texts.txt in the Texts
   viewer, and its font as font.png, drawn pixel by pixel in the Font
   viewer and built into the game's 1 bit font.
9. Sound and music: WAV import; music as MIDI through `midi_tsf.c`. Done
   (M13): sounds/NNN.wav and music/NNN.mid packed, the kit's own step and
   tune, and the Sounds viewer to check and hear them.
10. Bodies and animations: mesh import, bone selection and keyframes in
    the model viewer. Done (M14): static bodies from OBJ files, and the
    models viewer of a project edits key frames bone by bone. With it
    Phase 4 is done.

## Phase 5: play-test

Done (M15).

- Build and play, on every project tab, saves the project, builds it,
  reloads the floor (or starts the game again after a change to what a
  game reads when it starts: objects, texts, the font, scripts' caches,
  tracks, bodies, animations) and plays it in the Game viewer. F5 stops
  it; F10 goes back to the editor's tabs.
- `--stage=project-check` (`make project-check`) checks a project without
  a window: scripts and tracks that do not assemble; bodies, animations,
  scripts, tracks, texts, sounds, music, floors and rooms that objects
  and scripts name and the project has not; the start room and the
  rooms no camera shows; rooms no room link reaches from the start room.
  `make check` runs it on a new project. The Check viewer runs it in the
  editor.

## Milestones

| Milestone | Result |
|---|---|
| M1 (done) | 640 x 480 mode, mouse, widgets; the five viewers in the new layout |
| M2 (done) | Inspector and map panel on the running game |
| M3 (done) | Writers that pass the round-trip test |
| M4 (done) | Project profile, new-game command, pack tool, starter kit: a one-room game that plays |
| M5 (done) | The Rooms viewer: a project's collision boxes and zones from above, saved to its floor file, built and reloaded in the running game |
| M6 (done) | The Cameras viewer: place, aim and preview a project's cameras, the rooms they show and the zones that pick them |
| M7 (done) | Backgrounds: a project's own pictures, imported into the camera palettes, lined up with the boxes |
| M8 (done) | Painted masks tied to zones, for what a picture shows that the boxes do not hide |
| M9 (done) | The Objects viewer: every field, the name text, placing on the floor, saved to objects.txt and texts.txt |
| M10 (done) | Life scripts as text in the editor, checked as they are typed, built and played |
| M11 (done) | Tracks as text, checked against every shipped track, edited with their points on the floor |
| M12 (done) | A project's texts and its own font, edited and built into the game |
| M13 (done) | Sound and music: WAVE and MIDI files of the project's own, packed and heard |
| M14 (done) | Bodies from OBJ files and key frames edited bone by bone: Phase 4 done |
| M15 (done) | Phase 5: Build and play plays; the project check, without a window and in the editor |
| M16 (done) | A project's in-game menu works and Quit ends it; deleting a camera keeps its pictures with the right cameras |
| M17 (done) | A project's title menu and inventory, in the kit's window frame |
| M18 (done) | Animated bodies from OBJ files with bones, and animations checked against them |
| M19 (done) | Scripts with IF, ELSE and ENDIF blocks, coloured, with their track beside them |
| M20 (done) | New rooms from the Rooms tab, joined to the old room by a door |
