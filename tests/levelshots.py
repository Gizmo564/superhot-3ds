#!/usr/bin/env python3
# makes main.c open every level in turn and save both screens, for unattended runs in an emulator.
# Run on a COPY of port/:  python3 tests/levelshots.py source/main.c
import sys
p = sys.argv[1]
s = open(p).read()


def sub(a, b):
    global s
    assert s.count(a) == 1, a
    s = s.replace(a, b)


sub("int main(void) {", r'''static void shot(const char *name, int n) {
	for (int b = 0; b < 2; b++) {
		u16 h, w;
		u8 *fb = gfxGetFramebuffer(b ? GFX_BOTTOM : GFX_TOP, GFX_LEFT, &h, &w);
		char path[64];
		snprintf(path, sizeof path, "sdmc:/%s%02d_%s.bin", name, n, b ? "bot" : "top");
		GSPGPU_InvalidateDataCache(fb, w * h * 3);
		FILE *f = fopen(path, "wb");
		if (f) fwrite(fb, 1, w * h * 3, f), fclose(f);
	}
}
static void mark(const char *what, int n) {
	FILE *f = fopen("sdmc:/autotest.txt", "a");
	if (f) fprintf(f, "%s %d, linear free %lu\n", what, n, (unsigned long)linearSpaceFree()), fclose(f);
}

int main(void) {''')
sub("	calibration_screen();\n", "	int lv = 0, ticks = 0;\n")
sub("		u32 down = hidKeysDown(), held = hidKeysHeld();\n", r'''		u32 down = hidKeysDown(), held = hidKeysHeld();
		down = held = 0;
		ticks++;
		if (ticks == 20) crt = 0; // the loading pictures would still be up
		if (ticks == 5) shot("menu", 0), at = PLAYING, stage = lv, restart = true;
		if (ticks == 60) {
			if (lv < level_count) shot("level", lv); mark("level", lv);
			if (++lv <= level_count) stage = lv % level_count, restart = true, ticks = 6;
			else stage = 0, ticks = 1000;
		}
		// the tunnel out, then the subway disconnecting
		if (ticks == 1005) story_open(5), at = STORY;
		if (ticks == 1050) shot("tun", 0);
		if (ticks == 1120) shot("tun", 1);
		if (ticks == 1400) at = PLAYING, stage = 4, restart = true;
		if (ticks == 1460) crt = 0, bye = 7.2f;
		if (ticks == 1466) shot("bye", 0), bye = 10;
		if (ticks == 1472) shot("bye", 1), bye = 19;
		if (ticks == 1478) shot("bye", 2), mark("done", lv);
''')
open(p, 'w').write(s)
