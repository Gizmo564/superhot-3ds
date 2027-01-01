#!/bin/sh
# builds both versions, .3dsx and .cia:  sh release.sh 0.11.0
set -e
cd "$(dirname "$0")"
rm -rf build/*.o build/*.d build-faithful
make
cp speedtest.3dsx "superhot3ds-$1.3dsx"
make TARGET=faithful BUILD=build-faithful EXTRA=-DFAITHFUL APP_TITLE="Superhot Faithful"
cp faithful.3dsx "superhot3ds-faithful-$1.3dsx"
sh make-cia.sh "$1"
sh make-cia.sh "$1" faithful
