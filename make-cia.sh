#!/bin/sh
# packages the built game as .cia files for the HOME Menu:  sh make-cia.sh 0.6.5
# the animated banner comes from tools/banner.py
# a second argument "faithful" packages the Faithful build: its own title, icon and title ID, so both can be installed
set -e
cd "$(dirname "$0")"
T=cia/dl
if [ "$2" = faithful ]; then
	NAME="Superhot Faithful" ICON=faithful.png ELF=faithful.elf OUT="superhot3ds-faithful-$1.cia" CODE=CTR-H-SH3F ID=0xFF3D6
else
	NAME="Superhot 3DS" ICON=icon.png ELF=speedtest.elf OUT="superhot3ds-$1.cia" CODE=CTR-H-SH3D ID=0xFF3D5
fi
$T/bannertool/mac-x86_64/bannertool makesmdh -s "$NAME" -l "$NAME (personal port)" -p gizmo564 -i "$ICON" -o cia/icon.smdh
$T/bannertool/mac-x86_64/bannertool makebanner -ci cia/banner.cgfx -a cia/banner.wav -o cia/banner-animated.bnr
IFS=. read -r A B C <<V
$1
V
pack() { # banner file, output name, then any more makerom options
b="$1"; o="$2"; shift 2
$T/makerom/makerom -f cia -o "$o" -target t -elf "$ELF" -rsf cia/app.rsf -icon cia/icon.smdh -banner "$b" "$@" \
  -major "$A" -minor "$B" -micro "$C" -DAPP_TITLE=superhot -DAPP_PRODUCT_CODE="$CODE" -DAPP_UNIQUE_ID="$ID"
ls -l "$o"
}
# 0.6.5's animated banner crashed HOME Menu (stale bone lookup table). Refuse to pack a banner with one.
python3 tools/check_cgfx.py cia/banner.cgfx | tee /dev/stderr | grep -q "wrong: 0$" || exit 1
# only the Homebrew logo: a custom logo fails its signature check and crashes HOME Menu, and Logo: None
# stops the title from starting.
pack cia/banner-animated.bnr "$OUT"
