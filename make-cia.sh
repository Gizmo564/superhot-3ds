#!/bin/sh
# packages the built game as .cia files for the HOME Menu:  sh make-cia.sh 0.6.5
# the animated banner comes from tools/banner.py
set -e
cd "$(dirname "$0")"
T=cia/dl
$T/bannertool/mac-x86_64/bannertool makesmdh -s "Superhot 3DS" -l "Superhot 3DS (personal port)" -p gizmo564 -i icon.png -o cia/icon.smdh
$T/bannertool/mac-x86_64/bannertool makebanner -ci cia/banner.cgfx -a cia/banner.wav -o cia/banner-animated.bnr
IFS=. read -r A B C <<V
$1
V
pack() { # banner file, output name, then any more makerom options
b="$1"; o="$2"; shift 2
$T/makerom/makerom -f cia -o "$o" -target t -elf speedtest.elf -rsf cia/app.rsf -icon cia/icon.smdh -banner "$b" "$@" \
  -major "$A" -minor "$B" -micro "$C" -DAPP_TITLE=superhot -DAPP_PRODUCT_CODE=CTR-H-SH3D -DAPP_UNIQUE_ID=0xFF3D5
ls -l "$o"
}
# 0.6.5's animated banner crashed HOME Menu (stale bone lookup table). Refuse to pack a banner with one.
python3 tools/check_cgfx.py cia/banner.cgfx | tee /dev/stderr | grep -q "wrong: 0$" || exit 1
# only the Homebrew logo: a custom logo fails its signature check and crashes HOME Menu, and Logo: None
# stops the title from starting.
pack cia/banner-animated.bnr "superhot3ds-$1.cia"
