#!/bin/sh
# builds the Faithful version, .3dsx and .cia:  sh release.sh 0.14.0
# (the 3DS-tuned build stopped at 0.13.0; "make" without TARGET still compiles it)
set -e
cd "$(dirname "$0")"
rm -rf build-faithful
make TARGET=faithful BUILD=build-faithful EXTRA=-DFAITHFUL APP_TITLE="Superhot Faithful"
cp faithful.3dsx "superhot3ds-faithful-$1.3dsx"
sh make-cia.sh "$1" faithful
