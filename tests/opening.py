#!/usr/bin/env python3
# starts a new game from the menu, presses through the opening chat, then photographs level 1 with its words.
# Run on a COPY of port/:  python3 tests/opening.py source/main.c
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
	if (f) fprintf(f, "%s %d\n", what, n), fclose(f);
}

int main(void) {''')
sub("	calibration_screen();\n", "	int ticks = 0, chat = 0, play = 0, said = 0, shots = 0;\n")
sub("		u32 down = hidKeysDown(), held = hidKeysHeld();\n", r'''		u32 down = hidKeysDown(), held = hidKeysHeld();
		down = held = 0;
		ticks++;
		if (at == STORY) {
			if (!chat++) mark("story before", stage);
			if (chat % 3 == 0) down = KEY_A;
			if (chat % 90 == 0 && chat < 600) shot("open", chat / 90);
		}
		if (at == PLAYING) {
			if (!play++) mark("playing", stage);
			if (play == 20) crt = 0;
			if (word && said++ == 5 && shots < 4) shot("word", shots), mark("word shown", shots++);
			if (!word) said = 0;
			if (play == 1500) mark("done", shots);
		}
''')
sub("int r = main_step(down, &touch);\n", "int r = main_step(down, &touch);\n			if (ticks == 5) r = DO_START, menu_level = 0;\n")
open(p, 'w').write(s)
