# Making a game

The engine can run a game that is not one of the original six. A game of
your own is a project: a folder of text files that describe its rooms,
objects and scripts. The engine does not read the project directly. A
pack step builds the files the engine reads into the project's `build`
folder.

A new project starts from the starter kit: one room with four walls and a
crate, one camera, and a figure that you walk with the arrow keys. All of
it is made by the engine itself. Nothing in it comes from the original
games.

## Make, build and play a project

```sh
make project PROJECT=mygame     # a new project in ./mygame
make play PROJECT=mygame        # build it into mygame/build and play it
```

`make pack PROJECT=mygame` builds without playing. The same steps without
make:

```sh
AITD_PROJECT=mygame ./aitd --stage=new
AITD_PROJECT=mygame ./aitd --stage=pack
AITD_DATA_DIR=mygame/build ./aitd
```

The engine knows that a data folder holds a project when it finds
`PROJECT.INI` there. It runs the project as Alone in the Dark 3 runs, with
the project's name, and it goes straight into the start room. There is no
intro, menu or music yet.

Change a file, then run `make play` again to see the change.

## The project's files

| File | What it holds |
|---|---|
| `project.ini` | `name=`, and the room a new game starts in: `start_floor=`, `start_room=` |
| `floorNN.txt` | the rooms and cameras of floor `NN` |
| `objects.txt` | the objects: the player, and later everything else |
| `texts.txt` | the game's texts, one `@<id>:<text>` line each |
| `font.png` | the game's font, when it has its own |
| `life/NNN.life` | life script `NNN`, as text |
| `tracks/NNN.track` | track `NNN`, the path an object walks, as text |
| `backgrounds/NN_MM.png` | the background of camera `MM` of floor `NN`, when you have one |
| `sounds/NNN.wav` | sound `NNN`, a WAVE file |
| `music/NNN.mid` | music `NNN`, a standard MIDI file |
| `bodies/NNN.obj` | body `NNN` from an OBJ file, a static model |
| `bodies/NNN.body` | body `NNN` (3D model), in the engine's format |
| `anims/NNN.anim` | animation `NNN`, in the engine's format |

A semicolon starts a comment in every text file.

### Floors

```
room 0 0 0 0
hard -3200 -3000 -2400 0 -3200 3200 0 3
camera 0 76 896 0 260 260 260 1280 286 239
view 0
```

- `room <n> <x> <y> <z>` starts room `n`. Its position is in tenths of a
  unit, as in the room record.
- `hard <x1> <x2> <y1> <y2> <z1> <z2> <parameter> <type>` is a collision
  box of the last room, in the room's own units. `y` points down and the
  floor is at 0. Type 3 blocks every actor (`docs/formats.md`, "Room
  record").
- `zone ...` takes the same values and is a scene zone: type 0 links to
  the room in `parameter`.
- `camera <n> <alpha> <beta> <gamma> <x> <y> <z> <z offset> <focal x>
  <focal y>` is camera `n`, with the values of the camera record. Angles
  are 1024ths of a turn, and the position is in tenths.
- `mask <room> <x1> <z1> <x2> <z2>` is a painted mask of the last
  camera: the part of its picture in `backgrounds/NN_MM_mK.png` (white
  where it covers) is drawn again over an actor whose box lies in the
  zone, in the room's units.
- `view <room>` says that the last camera shows that room. A room's list
  of cameras comes from these lines. `view <room> <x1> <z1> <x2> <z2>`
  also gives the camera a zone in that room, in the room's units: the
  game shows the room through this camera while the player is in the
  zone. Without a zone, the camera's zone is the whole room.

The pack step draws each camera's background from the collision boxes,
flat shaded and seen through that camera. A box lower than 1200 units is
drawn as a crate. A crate gets a mask, so that it hides an actor who
stands behind it.

### Objects

```
object 1 body=0 flags=0x41 zv_type=2 floor=0 room=0 x=0 y=0 z=0 beta=0 life=0 life_mode=1 anim=0 anim_type=1 track_mode=1
```

The fields are those of `OBJETS.ITD` (`docs/formats.md`, "Objects and
variables"): `actor`, `body`, `flags`, `zv_type`, `found_body`,
`found_name`, `found_flags`, `found_life`, `x`, `y`, `z`, `alpha`,
`beta`, `gamma`, `floor`, `room`, `life_mode`, `life`, `zone_life`,
`anim`, `frame`, `anim_type`, `next_anim`, `track_mode`, `track_number`,
`track_position` and `mark`. A field that a line does not give is -1, or
0 for the flags, the position, the angles and the modes. Object 1 is the
player.

### Life scripts

A life script is one instruction a line, in the names of
`docs/scripting.md`. The kit's player script:

```
DO_MOVE
ANIM_MOVE 0 1 1 0 2 0 0
END
```

`ANIM_MOVE` takes the animations to stand, walk, run, stop, step back,
turn right and turn left.

An `IF_` instruction without a label runs the lines up to its `ENDIF`,
and an `ELSE` between them gives what runs when the test fails:

```
IF_INF DIST(1) 2000
  MOVE 0 0
  ANIM_REPEAT 0
ELSE
  MOVE 3 0
  ANIM_REPEAT 9
ENDIF
END
```

Blocks go inside each other, and the indentation is only for reading.
Other jumps (`GOTO`, `CASE`, an `IF_` with a label) go to labels such as
`@20:`. To see how the original games write a script, list one of
theirs:

```sh
AITD_DATA_DIR=data/INDARK3 AITD_LIFE=647 ./aitd --stage=life-text
```

The text form is in `src/editor/life_text.c`. A script that does not
assemble stops the pack step with its file, line and reason.

## Pictures of your own

A camera's background is drawn from the boxes until the project has a
picture for it: `backgrounds/NN_MM.png` for camera `MM` of floor `NN`.

1. In the editor's Cameras tab, select the camera and click **Export
   draft**. This writes the drawing as `backgrounds/NN_MM_draft.png`.
2. Paint over the draft, so that the walls, the floor and the objects
   stay where the boxes are. Save it as `backgrounds/NN_MM.png`.
3. Click **Read pictures** to see it in the preview, with the boxes as
   wires over it when **Boxes** is on. **Build and play** puts it in the
   game.

The pack step reads 8 bit PNG files (RGB, RGBA, grey or palette), not
interlaced. A picture that is not 320 x 200 is scaled to that size. The
game shows it in 256 colours: palette entries 0 to 15 are the
interface's, 64 to 127 are the figures' (the kit's skin, shirt, trousers
and hair) and 240 to 255 are white, so the picture gets the other 160,
picked by median cut. A crate's mask still comes from its box, so keep
the crate where the box is.

## Masks

A box lower than 1200 units gets a mask by itself. Anything else that
should hide an actor needs a painted mask: a pillar, a tall cupboard, a
door frame, or something your picture shows that has no box at all.

In the editor's Masks tab:

1. Choose the camera and click **New mask**.
2. Paint the mask on the picture by dragging. **Erase** rubs it out, and
   **Brush** sets the size. **From box** adds what collision box **Box**
   of the mask's room covers in the picture.
3. Set the zone: **Zone behind box** takes what lies behind that box as
   the camera sees it, or type the four values. The plan under the
   picture shows the room's boxes and the zone.
4. **Build and play**, and walk behind it.

The engine draws a mask over an actor whose whole box is inside the
zone.

## Change objects in the editor

The Objects tab lists the project's objects. The side panel has the
selected object's fields, in the order of `objects.txt`, and its name:
the text of `found_name` in `texts.txt`, which the inventory and the
messages show. **Give it a name** makes a new text for an object that
has none.

The floor map shows the objects on the floor the game is on. Drag one to
move it. **New** copies the selected object as the next number. **Off
floor** takes an object off every floor; it keeps its number, because
scripts refer to objects by number.

The game reads the objects when it starts, so **Build and play** after a
change to objects or texts starts the game again from its start room.
The editor writes `objects.txt` and `texts.txt` again when it saves,
without their comments.

### Tracks

An object with `track_mode=3` walks track `track_number`, a list of
commands, one a line:

```
GOTO 0 -2200 2200
GOTO 0 1150 2200
REWIND
```

`GOTO <room> <x> <z>` walks to a point of a room, `REWIND` starts the
track again and `END` stops. The others (`WARP`, `GOTO_Y`, `ROTATE`,
`MARK`, `STOP`, `ANGLES`, ...) are in `src/editor/track_text.c`. The
object's life script runs `DO_MOVE`, which follows the track, and plays
a walking animation, which carries the object forward. The kit's guard,
object 2, does that with `life/001.life`.

The engine's forward is -z: an object with beta 0 faces -z. It turns
towards each point, but a point exactly behind it does not turn it, so
start an object facing its first point.

To see how the original games write a track:

```sh
AITD_DATA_DIR=data/INDARK3 AITD_TRACK=5 ./aitd --stage=life-text
```

## Change tracks in the editor

The Tracks tab lists the project's tracks and the objects that walk
each. The text of the selected one is on the right, checked as you type,
and under it the floor the game is on shows the track's points joined in
their order. Drag a point to move it. With **Add** on, click the floor
to add a `GOTO` there, before the track's `END` or `REWIND`. **Delete
point** removes the selected point's line. As objects keep their place
in their track, **Build and play** after a track change starts the game
again.

## Texts and the font

In a project, the editor's Texts tab lists `texts.txt`. Change the
selected text in its field; **New text** adds one with the next free id,
and **Delete** removes the selected one. The line under the field shows
the text in the game's font.

The game's font is the kit's 8 x 8 font until the project has
`font.png`: 16 columns and 14 rows of glyphs, characters 32 to 255 in
rows, a glyph's size the picture's width over 16 and height over 14,
lit where a pixel is bright. Paint it in any program, or in the editor's
Font tab: click a character in the grid, then click its pixels (a drag
goes on setting or clearing them). **W** and **H** size every glyph, up
to 15 by 16. A glyph is as wide as its last lit column, and an empty one
is a space.

The game reads its texts and its font when it starts, so **Build and
play** after a change starts it again.

## Models and animations

A body can be an OBJ file, `bodies/NNN.obj`, as most 3D programs write
it: points (`v`), polygons (`f`, up to 16 corners) and materials
(`usemtl`, with their `Kd` colours from `mtllib`). The pack step makes a
static body of it, up to 400 points and 400 polygons. `y` points up in
the file and down in the game, and a file unit is 1000 game units (a
figure is about 1700 tall) unless a line `# aitd scale <n>` says
otherwise. Faces are front faces when their corners go round
anticlockwise seen from outside, as OBJ files have them.

A body keeps its colours in every room, so the pack step paints each
face in one of the figures' ramps (skin, shirt, trousers, hair), lighter
or darker by the way it faces: a material named after one of them, or
with words like `red`, `blue`, `wood`, takes it; otherwise the nearest
ramp to its `Kd` colour.

An OBJ file can have bones too, and then the body is animated. Declare
each bone on a line of its own, a parent before its children:

```
# aitd bone body - 0 0 0
# aitd bone arm body 0.3 1.4 0
# aitd bone hand arm 0.3 0.8 0
```

That is the bone's name, its parent's name (`-` for the first bone, the
root) and its pivot, the point it turns about, in the file's
coordinates. The root turns about the model's origin, whatever its line
says, and takes the object's own angles in the game; up to 32 bones.
The faces after a group line (`g name` or `o name`) belong to the bone
of that name, and a point belongs to the bone of the first face that
uses it. A face whose points are in two bones stretches between them as
they turn. A group that names no bone is an error.

The engine's own format (`bodies/NNN.body`) works as well; the kit's
figure is one. Animations are `anims/NNN.anim`, and an animation has an
angle for each bone of the body it plays on: the check reports an
object, or a script, that plays an animation with another number of
bones on its body.

In a project, the editor's Models tab shows the bodies, the animations
that fit the selected body (those with as many bones as it has) and the
selected animation's key frames, with the body in the pose of
the selected frame (the wheel turns it; **Play** runs the frames). The
side panel changes the frame's time (1/60 s), its step (how far the
object moves during it) and the selected bone's angles, 1024 a turn.
**Add frame** copies the frame after it, **Delete frame** removes it and
**New anim** copies the animation as the next number. When the
animation's bones are not the selected body's, **New anim** makes one
frame of that body standing still instead, to pose from. Bone 0 takes the
object's own angles in the game. A game reads animations when it starts,
so **Build and play** starts it again.

## Sound and music

Sounds are WAVE files, `sounds/NNN.wav`: PCM, 8 or 16 bit, mono or
stereo, 4 to 48 kHz. The pack step makes each one mono 8 bit, which is
what the game's mixer plays. Scripts play them by number: `SAMPLE n`,
`REP_SAMPLE`, or `ANIM_SAMPLE n anim frame`, which plays sound n when the
object's animation `anim` reaches key frame `frame`. The kit's step
sound plays on the walk that way.

Music is standard MIDI files, `music/NNN.mid`, played with the host's
synthesizer (on Linux, the web and the consoles, a soundfont: see
`AITD_SOUNDFONT`). `MUSIC n` plays music n; asking for the one already
playing does nothing, so a script can ask every frame. The kit's tune is
`music/000.mid`.

The editor's Sounds tab lists both, with what each file is, or why the
game cannot play it. **Play** sounds a file as the game will.

## Change scripts in the editor

In a project, the editor's Life tab shows the project's scripts and the
objects that run each one. Click the text to type in it; Escape lets go
of the keyboard, so that Tab and the number keys switch tabs again. Each
change is assembled at once: the first line that does not assemble is
lit, and the reason is under the text. The text is coloured: control
flow, labels, numbers, variables and comments each have a colour, and
Enter starts the new line as far in as the one before.

Beside the script is the track it goes with: the track of an object
that runs the script in track mode 3, or one the script starts with
`MOVE 3 <track>`. When there are more, **<** and **>** go through them,
and **Edit in Tracks** opens the selected one in the Tracks tab.

In a game that is not a project, the Life tab shows the game's scripts
the same way, read only, with the variables at their values as the game
runs, a bar beside the lines that ran the last time, and the track
beside it.

**New** makes the next script. Choosing another script, or leaving the
tab, saves the one you were changing. **Build and play** saves it,
builds the project, reloads the floor with the new scripts and plays
it in the Game tab; F5 stops it.

## Change rooms in the editor

While a project plays, F10 opens the editor. Its Rooms tab shows the
rooms of the floor the game is on, from above:

- Click a collision box or a zone to select it. Drag it to move it, or
  drag one of its corners to size it. The wheel zooms.
- The side panel shows the selected box's values, and makes, copies and
  deletes boxes and zones.
- Under the box values are the selected room's position, in tenths, and
  **New room**. Its buttons **+X**, **-X**, **+Z** and **-Z** make a
  room on that side of the selected room, in the room's own axes, as
  the plan shows them. The new room has the same size and four walls,
  and its wall on that side lies on the old room's wall. A door 1200
  units wide goes through the middle of both walls. Each room gets a
  room link zone in the door, on the side nearer the other room, with a
  gap between the two so that a step through one does not land in the
  other. A new camera in a corner of the new room shows it. Make the
  floor's rooms this way and the doors and links stay right; a room
  moved afterwards needs its door and links moved with it.
- The plan also shows the floor's other rooms at the same height, dim,
  with their numbers.
- **Save** writes `floorNN.txt`. The editor writes the whole file, so the
  comments in it are lost.
- **Build and play** saves, builds the project, reloads the floor and
  plays it in the Game tab. F5 stops it.

The Cameras tab works on the same floor:

- The view shows the background the selected camera will get, and
  changes as you change the camera.
- The side panel has the camera's values. **Aim at its room** turns the
  camera to the middle of the first room it shows. **New** copies the
  selected camera, and **Delete** removes it: the cameras after it are
  renumbered with their pictures and masks, its own files go to
  `backgrounds/deleted`, and the floor is saved at once. A floor keeps
  one camera.
- **Shows** says which rooms the camera shows. **Own zone** gives the
  camera a zone in a room, so that two cameras can share a room.
- The floor map shows the cameras and, as dots, the floor the selected
  camera sees. Drag a camera to move it.

Save, Build and play and Revert work on both tabs together. The editor
finds the project's folder in `build/PROJECT.INI`, which the pack step
writes.

## Check a project

```sh
make project-check PROJECT=mygame
```

checks the project's sources without building them, and the editor's
Check tab does the same. Errors are what stops the build or the game: a
script or a track that does not assemble, and a body, animation, script,
track, text, sound, music, floor or room that an object or a script
names and the project has not. Warnings are rooms no camera shows and
rooms no room link reaches from the start room; a script may still
move the player there.

## Menus and the inventory

A project starts on its title menu: a new game, load a game, or quit.
Its rows are texts 11 to 13 of `texts.txt`. Left alone for a while,
the menu draws itself again. **Build and play** in the editor, and
`--stage=game`, skip it and start in the start room.

Escape opens the game's menu: back to the game, save, load, difficulty,
music, sound, detail and quit. Its rows are texts 41 to 50 and 53.
Quit goes back to the title menu, and Quit there ends the program.

The inventory shows the objects the player carries in a framed list,
the chosen one turning in a window, and its actions beside it. An
object's actions are the bits of its `found_flags`, and each action's
name is text 23 plus the bit: 23 Use, 24 Eat or drink, and so on to
33 Put down. Text 10 says the player cannot carry any more.

The menus, the save screen and the inventory share the kit's window
frame and colours 1 to 4 of the palette. A new project has every text
named here; the check warns when one is missing.

## What is not there yet


- Textures: an OBJ file's texture coordinates and pictures are ignored,
  and every face is one flat colour.
- Pictures of the project's own for the menus and the inventory: they
  are the kit's window frame on black.
