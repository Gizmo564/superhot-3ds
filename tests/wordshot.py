#!/usr/bin/env python3
# opens one level and holds test words on screen, for a picture of the emulator's window.
# Run on a COPY of port/:  python3 tests/wordshot.py source/main.c
import sys
p = sys.argv[1]
s = open(p).read()


def sub(a, b):
    global s
    assert s.count(a) == 1, a
    s = s.replace(a, b)


sub("	calibration_screen();\n", "	int ticks = 0;\n")
sub("		u32 down = hidKeysDown(), held = hidKeysHeld();\n", r'''		u32 down = hidKeysDown(), held = hidKeysHeld();
		down = held = 0;
		ticks++;
		if (ticks == 5) at = PLAYING, stage = 3, restart = true;
		if (ticks == 20) crt = 0;
''')
sub("				if (say_new) hud_said(word);\n", '''				if (say_new) hud_said(word);
				word = ticks / 600 % 2 ? "/bold word" : "testing words";
''')
open(p, 'w').write(s)
