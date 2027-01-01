#!/usr/bin/env python3
# records every action at a fixed 60 steps a second, for a video. Run on a COPY of port/:
#   python3 tests/animtest.py source/main.c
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
	snprintf(path, sizeof path, "sdmc:/%s.bin", name);
	GSPGPU_InvalidateDataCache(fb, w * h * 3);
	FILE *f = fopen(path, "wb");
	if (f) fwrite(fb, 1, w * h * 3, f), fclose(f);
}
static void bottom(const char *name) {
	u16 h, w;
	u8 *fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &h, &w);
	char path[64];
	snprintf(path, sizeof path, "sdmc:/%s.bin", name);
	FILE *f = fopen(path, "wb");
	if (f) fwrite(fb, 1, w * h * 3, f), fclose(f);
}
static void mark(const char *what) {
	FILE *f = fopen("sdmc:/anim.txt", "a");
	if (f) fprintf(f, "%s\n", what), fclose(f);
}

int main(void) {''')
sub("	calibration_screen();\n\n	// stand", "\n	int step = 0, wait = 0, k = 0, rec = 0, tick = 0, nrec = 0;\n	bool fast = false;\n	const char *label = \"\";\n\n	// stand")
sub("		if (dt > 0.1f) dt = 0.1f;", "		dt = 1 / 60.0f;")
sub("			float target = time_scale_target(walked, turnRate);", "			float target = fast ? 1 : time_scale_target(walked, turnRate);")
sub("		u32 down = hidKeysDown(), held = hidKeysHeld();\n", r'''		u32 down = hidKeysDown(), held = hidKeysHeld();
		down = held = 0;
		if (rec > 0 && (tick++ & 1) == 0) { // every other step: 30 pictures a second
			char name[32], line[80];
			snprintf(name, sizeof name, "f_%04d", nrec);
			shot(name);
			snprintf(line, sizeof line, "%d %s", nrec++, label);
			mark(line);
		}
		if (rec > 0) rec--;
#define NEXT(n) (wait = (n), step++)
#define REC(text, n) (label = text, rec = (n), tick = 0)
		if (wait > 0) wait--;
		else {
			static const u32 secret[10] = {KEY_DUP, KEY_DUP, KEY_DDOWN, KEY_DDOWN, KEY_DLEFT, KEY_DRIGHT, KEY_DLEFT, KEY_DRIGHT, KEY_B, KEY_A};
			static const char *const kinds[] = {"fists", "pistol", "shotgun", "rifle", "katana", "bat", "bottle", "vase"};
			switch (step) {
			case 0: set.layout = 0; set.foes = FOES_OFF; NEXT(6); break;
			case 1: down = secret[k]; if (++k < 10) wait = 2; else NEXT(4); break;
			case 2: down = KEY_A; NEXT(140); break;
			case 3: bottom("rocket"); mark("rocket"); down = KEY_B; NEXT(6); break;
			case 4: down = KEY_DDOWN; NEXT(3); break;
			case 5: down = KEY_A; k = 0; NEXT(20); break;
			case 6: set.weapon = k; restart = true; NEXT(20); break;
			case 7: REC(kinds[k], k == IT_SHOTGUN ? 60 : 36); NEXT(4); break;
			case 8: down = KEY_R; NEXT(k == IT_SHOTGUN ? 56 : 32); break;
			case 9: if (k == IT_FIST) { down = KEY_R; REC("fists, other hand", 24); wait = 24; } step++; break;
			case 10: if (++k < IT_COUNT) step = 6; else NEXT(4); break;
			case 11: set.layout = 1; set.weapon = IT_FIST; restart = true; NEXT(20); break;
			case 12: {
				ItemDraw list[MAX_ITEM_DRAWS];
				int n = game_items(list);
				for (int i = 0; i < n; i++)
					if (list[i].kind == IT_KATANA) {
						float dx = list[i].rows[3] - start[0], dz = list[i].rows[11] - start[2], d = hypotf(dx, dz);
						yaw = atan2f(-dx, -dz);
						feet[0] = list[i].rows[3] - dx / d * 1.3f, feet[2] = list[i].rows[11] - dz / d * 1.3f;
						pitch = atan2f(list[i].rows[7] - feet[1] - eye, 1.3f);
					}
				NEXT(10); break; }
			case 13: REC("take the katana", 36); NEXT(6); break;
			case 14: down = KEY_R; NEXT(30); break;
			case 15: pitch = -0.05f; NEXT(6); break;
			case 16: fast = true; REC("throw it", 60); NEXT(6); break;
			case 17: down = KEY_L; NEXT(60); break;
			case 18: fast = false; set.layout = 0; set.foes = FOES_MIXED; set.weapon = IT_SHOTGUN; set.endless = 1; restart = true; NEXT(30); break;
			case 19: fast = true; NEXT(110); break;
			case 20: case 22: case 24: {
				float nearest = 1e9f;
				for (int i = 0; i < MAX_ENEMIES; i++) {
					Pose pose;
					float q[3], eyaw, appear;
					if (!game_enemy(i, &pose, q, &eyaw, &appear) || appear < 1) continue;
					float ax = q[0] - feet[0], az = q[2] - feet[2], d = hypotf(ax, az);
					if (d < nearest) nearest = d, yaw = atan2f(-ax, -az), pitch = atan2f(q[1] + 1.1f - feet[1] - eye, d);
				}
				if (step == 20) REC("armed enemies", 300);
				NEXT(20); break; }
			case 21: down = KEY_R; NEXT(70); break;
			case 23: down = KEY_R; NEXT(70); break;
			case 25: down = KEY_R; NEXT(110); break;
			case 26: set.foes = FOES_PISTOLS; restart = true; NEXT(110); break;
			case 27: pitch = -0.15f; for (int i = 0; i < MAX_ENEMIES; i++) game_break(i, cam); REC("all down", 40); NEXT(45); break;
			case 28: NEXT(40); break;
			case 29: bottom("word"); shot("wordtop"); mark("word"); NEXT(4); break;
			default: mark("done"); quit = true; break;
			}
		}
''')
open(p, "w").write(s)
