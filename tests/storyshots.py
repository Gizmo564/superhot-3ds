#!/usr/bin/env python3
# makes main.c play every story scene with the buttons pressed for it, saving screens as it goes,
# for unattended runs in an emulator. Run on a COPY of port/:  python3 tests/storyshots.py source/main.c
import sys
p = sys.argv[1]
first = sys.argv[2] if len(sys.argv) > 2 else '0'
s = open(p).read()


def sub(a, b):
    global s
    assert s.count(a) == 1, a
    s = s.replace(a, b)


sub("int main(void) {", r'''static void shot(const char *kind, int n, int k) {
	for (int b = 0; b < 2; b++) {
		u16 h, w;
		u8 *fb = gfxGetFramebuffer(b ? GFX_BOTTOM : GFX_TOP, GFX_LEFT, &h, &w);
		char path[64];
		snprintf(path, sizeof path, "sdmc:/%s%02d_%02d_%s.bin", kind, n, k, b ? "bot" : "top");
		GSPGPU_InvalidateDataCache(fb, w * h * 3);
		FILE *f = fopen(path, "wb");
		if (f) fwrite(fb, 1, w * h * 3, f), fclose(f);
	}
}
static void mark(const char *what, int n, int k) {
	FILE *f = fopen("sdmc:/autotest.txt", "a");
	if (f) fprintf(f, "%s %d %d\n", what, n, k), fclose(f);
}

int main(void) {''')
sub("	calibration_screen();\n", "	int scene = FIRST_SCENE, ticks = 0, frames = 0; bool open = false;\n")
sub("		if (at == STORY) {\n			int r = story_step(down, dt);", r'''		if (!open) {
			while (scene < 40 && !story_open(scene)) scene++;
			if (scene >= 40) { mark("done", 0, 0); while (aptMainLoop()) gspWaitForVBlank(); break; }
			open = true; ticks = 0; frames = 0; at = STORY;
		}
		if (at == STORY) {
			ticks++; frames++;
			int r = story_step(frames % 3 ? 0 : KEY_A, 0.1f);''')
sub("			if (r == STORY_ON) continue;\n", r'''			if (ticks % (scene == 23 ? 10 : 60) == 5 && ticks < 60 * 40) shot("story", scene, ticks / (scene == 23 ? 10 : 60)), mark("shot", scene, ticks);
			if (r == STORY_ON && ticks < 9000) continue;
			mark(r == STORY_ON ? "stuck" : "end", scene, ticks);
			scene++; open = false; at = AT_MENU; continue;
''')
open(p, 'w').write(s.replace('FIRST_SCENE', first))
