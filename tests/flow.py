#!/usr/bin/env python3
# finishes level 5 for you, presses through the story that follows and checks the next level comes up.
# Run on a COPY of port/:  python3 tests/flow.py source/main.c
import sys
p = sys.argv[1]
s = open(p).read()


def sub(a, b):
    global s
    assert s.count(a) == 1, a
    s = s.replace(a, b)


sub("int main(void) {", r'''static void shot(const char *name) {
	u16 h, w;
	u8 *fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &h, &w);
	char path[64];
	snprintf(path, sizeof path, "sdmc:/flow_%s.bin", name);
	GSPGPU_InvalidateDataCache(fb, w * h * 3);
	FILE *f = fopen(path, "wb");
	if (f) fwrite(fb, 1, w * h * 3, f), fclose(f);
}
static void mark(const char *what, int n) {
	FILE *f = fopen("sdmc:/autotest.txt", "a");
	if (f) fprintf(f, "%s %d\n", what, n), fclose(f);
}

int main(void) {''')
sub("	calibration_screen();\n", "	int ticks = 0, phase = 0;\n")
sub("		u32 down = hidKeysDown(), held = hidKeysHeld();\n", r'''		u32 down = hidKeysDown(), held = hidKeysHeld();
		down = held = 0;
		ticks++;
		if (phase == 0 && ticks == 5) at = PLAYING, stage = 4, restart = true, phase = 1;
		if (phase == 1 && ticks == 40) mark("playing", stage), onward = true, phase = 2;
		if (phase == 2 && at == STORY) mark("story before", stage), phase = 3;
		if (phase == 3 && at == STORY && ticks % 3 == 0) down = KEY_A;
		if (phase == 3 && at == PLAYING) mark("back to level", stage), phase = 4, ticks = 0;
		if (phase == 4 && ticks == 20) crt = 0;
		if (phase == 4 && ticks == 60) shot("level"), mark("done, loaded", loaded), phase = 5;
''')
open(p, 'w').write(s)
