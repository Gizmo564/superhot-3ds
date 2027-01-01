# superhot-3ds

A personal Nintendo 3DS port, built from a copy of the game that the builder owns.
This repository holds only the port's code and converters. No game files, and nothing made from them, are included:
run the converters in `tools/` against your own copy to make `romfs/` and the generated headers in `source/`.

## Builds

`sh release.sh X.Y.Z` builds the 3DS and Faithful versions; CHANGES.md lists how they differ.
