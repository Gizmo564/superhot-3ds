#!/bin/sh
# builds Superhot 3DS (the Faithful rules), .3dsx and .cia:  sh release.sh 0.15.0
# (the 3DS-tuned build stopped at 0.13.0; "make" without TARGET still compiles it)
set -e
cd "$(dirname "$0")"
rm -rf build-faithful
make TARGET=faithful BUILD=build-faithful EXTRA=-DFAITHFUL APP_TITLE="Superhot 3DS"
cp faithful.3dsx "superhot3ds-$1.3dsx"
sh make-cia.sh "$1"
