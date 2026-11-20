# PlayStation Vita

The Vita build stretches the frame 4:3 into the 960 x 544 screen, plays
sound on one audio port and reads the buttons and the left stick. One
package, one LiveArea bubble, holds every game. It needs a Vita with
HENkaku or Ensō.

This build compiles, but it has not been run on a Vita or in Vita3K yet.

## Build

Install [VitaSDK](https://vitasdk.org) in `~/vitasdk`, or set `VITASDK`,
then:

```sh
make vita
```

This writes `build/vita/aitd.vpk` (title ID AITD00001). The LiveArea icon,
background and start-up image are the files in `sce_sys/`. Without them
the package uses the pictures `make art` makes from `data/INDARK`, and
without those the system's default look.

## Install

Install `aitd.vpk` with VitaShell, then copy each game's installed files
into its own folder of `ux0:data/aitd`. The folder's name does not matter;
the engine tells the games apart by their files:

| Game | Suggested folder |
|---|---|
| Alone in the Dark | `ux0:data/aitd/INDARK` |
| Jack in the Dark | `ux0:data/aitd/JACK` |
| Alone in the Dark 2 | `ux0:data/aitd/INDARK2` |
| Alone in the Dark 3 | `ux0:data/aitd/INDARK3` |
| Time Gate: Knight's Chase (DOS) | `ux0:data/aitd/TIMEGATE` |
| Time Gate: Knight's Chase (Windows) | `ux0:data/aitd/KNIGHTS` |

When the app finds one game it starts it. With several it lists them: Up
and Down choose, X plays, O quits. It remembers your last choice in
`ux0:data/aitd/last.txt`. Settings that other platforms take from `AITD_*`
variables go into `aitd.env` in the game's folder, one `NAME=VALUE` per
line.

To change game, quit and start the app again.

## Controls

The same as on the PSP: see [../psp/README.md](../psp/README.md#controls).
