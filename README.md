# superhot-3ds

A personal Nintendo 3DS port, built from a MacOS copy of the game.
This repository holds only the port's code and converters. No game files, and nothing made from them, are included:
run the converters in `tools/` against your own copy to make `romfs/` and the generated headers in `source/`.

## Builds

`sh release.sh X.Y.Z` builds the Faithful version; CHANGES.md lists what changed.

## Converters

Run from `port/` on your own copy. pack.py, then say.py, story.py and finale.py (run finale.py again whenever
story.py has run). spin.py, walk.py, guru.py, stun.py and adpcm.py add the later pieces. spin.py edits the packed
rooms, so keep a copy of level_full.bin and level_ao.bin if you want to run it again.
