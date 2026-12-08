# Third-party code

These headers are copied unchanged from their upstream projects. They keep
their own licences, which are compatible with the GPL that covers the rest
of the engine.

| File | Project | Licence |
|---|---|---|
| `tsf.h` | TinySoundFont by Bernhard Schelling | MIT |
| `tml.h` | TinyMidiLoader by Bernhard Schelling | zlib |
| `stb_vorbis.c` | stb_vorbis 1.25 by Sean Barrett | MIT or public domain |
| `minimp3.h` | minimp3 by lieff, commit 6f07938 | CC0 (public domain) |

The hosts without a system MIDI synthesizer use `tsf.h` and `tml.h` to
play the Time Gate music from a General MIDI soundfont (`.sf2`) that you
provide. Every host uses `stb_vorbis.c` to play CD audio tracks that are
Ogg Vorbis files, as in the GOG release of Alone in the Dark 3, and
`minimp3.h` to play the tracks that are MP3 files, as in the GOG release
of Alone in the Dark.
