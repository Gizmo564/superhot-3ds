#!/usr/bin/env python3
# makes main.c play through a script and save screenshots, for unattended runs in an emulator.
# Run on a COPY of port/:  python3 tests/autotest.py source/main.c
import sys
p = sys.argv[1]
s = open(p).read()
def sub(a, b):
    global s
    assert s.count(a) == 1, a
    s = s.replace(a, b)

sub("int main(void) {", r'''static void shot(const char *name) {
	for (int b = 0; b < 2; b++) {
		u16 h, w;
		u8 *fb = gfxGetFramebuffer(b ? GFX_BOTTOM : GFX_TOP, GFX_LEFT, &h, &w);
		char path[64];
		snprintf(path, sizeof path, "sdmc:/s_%s_%s.bin", name, b ? "bot" : "top");
		GSPGPU_InvalidateDataCache(fb, w * h * 3);
		FILE *f = fopen(path, "wb");
		if (f) fwrite(fb, 1, w * h * 3, f), fclose(f);
	}
}
static void mark(const char *what) {
	FILE *f = fopen("sdmc:/autotest.txt", "a");
	if (f) fprintf(f, "%s\n", what), fclose(f);
}

int main(void) {''')
sub("	calibration_screen();\n\n	// stand", "\n	int step = 0, wait = 0, k = 0;\n\n	// stand")

sub("		u32 down = hidKeysDown(), held = hidKeysHeld();\n", r'''		u32 down = hidKeysDown(), held = hidKeysHeld();
		down = held = 0;
#define NEXT(n) (wait = (n), step++)
		if (wait > 0) wait--;
		else {
			static const u32 secret[10] = {KEY_DUP, KEY_DUP, KEY_DDOWN, KEY_DDOWN, KEY_DLEFT, KEY_DRIGHT, KEY_DLEFT, KEY_DRIGHT, KEY_B, KEY_A};
			static const char *const kinds[] = {"fists", "pistol", "shotgun", "rifle", "katana", "bat", "bottle", "vase"};
			char name[40];
			switch (step) {
			case 0: set.layout = 1; set.foes = FOES_OFF; set.weapon = IT_PISTOL; NEXT(12); break;
			case 1: shot("menu"); mark("menu"); NEXT(2); break;
			case 2: down = secret[k]; if (++k < 10) wait = 2; else NEXT(130); break;
			case 3: shot("rocket"); mark("rocket"); down = KEY_B; NEXT(8); break;
			case 4: down = KEY_DDOWN; NEXT(4); break; // back round to superhot.exe
			case 5: down = KEY_DDOWN; NEXT(4); break;
			case 6: down = KEY_DDOWN; NEXT(4); break;
			case 7: down = KEY_A; NEXT(12); break; // SETTINGS
			case 8: shot("settings"); mark("settings"); down = KEY_B; NEXT(8); break;
			case 9: down = KEY_DUP; NEXT(4); break;
			case 10: down = KEY_DUP; NEXT(4); break;
			case 11: down = KEY_A; NEXT(30); break; // superhot.exe
			case 12: pitch = -0.55f; NEXT(30); break;
			case 13: shot("laid"); mark("laid"); set.layout = 0; k = 0; NEXT(2); break;
			case 14: set.weapon = k; restart = true; NEXT(16); break;
			case 15: snprintf(name, sizeof name, "w_%s", kinds[k]); shot(name); mark(name); down = KEY_R; NEXT(k >= IT_PISTOL && k <= IT_RIFLE ? 2 : 1); break;
			case 16: snprintf(name, sizeof name, "u_%s", kinds[k]); shot(name); if (++k < IT_COUNT) step = 14, wait = 8; else step = 60, wait = 4; break;
			case 60: set.weapon = IT_KATANA; restart = true; NEXT(16); break;
			case 61: down = KEY_R; k = 0; NEXT(1); break; // the swing, frame by frame
			case 62: snprintf(name, sizeof name, "k%02d", k); shot(name); mark(name); if (++k < 12) wait = 1; else step = 63, wait = 4; break;
			case 63: set.weapon = IT_BAT; set.foes = FOES_FISTS; restart = true; NEXT(70); break;
			case 64: { // stand by the nearest and look at him
				float nearest = 1e9f, tx = 0, ty = 0, tz = 0;
				for (int i = 0; i < MAX_ENEMIES; i++) {
					Pose pose;
					float q[3], eyaw, appear;
					if (!game_enemy(i, &pose, q, &eyaw, &appear) || appear < 1) continue;
					float d = hypotf(q[0] - feet[0], q[2] - feet[2]);
					if (d < nearest) nearest = d, tx = q[0], ty = q[1], tz = q[2];
				}
				if (nearest < 1e8f) {
					yaw = atan2f(-(tx - feet[0]), -(tz - feet[2]));
					feet[0] = tx + sinf(yaw) * 1.8f, feet[2] = tz + cosf(yaw) * 1.8f;
					pitch = atan2f(ty + 1.2f - feet[1] - eye, 1.8f);
				}
				NEXT(2); break; }
			case 65: down = KEY_R; k = 0; NEXT(1); break;
			case 66: snprintf(name, sizeof name, "b%02d", k); shot(name); mark(name); if (++k < 6) wait = 1; else { set.foes = FOES_OFF; restart = true; step = 17; wait = 4; } break;
			case 17: set.layout = 1; set.weapon = IT_FIST; restart = true; NEXT(20); break;
			case 18: { // walk up to the katana and look at it
				ItemDraw list[MAX_ITEM_DRAWS];
				int n = game_items(list);
				for (int i = 0; i < n; i++)
					if (list[i].kind == IT_KATANA) {
						float dx = list[i].rows[3] - start[0], dz = list[i].rows[11] - start[2], d = hypotf(dx, dz);
						yaw = atan2f(-dx, -dz);
						feet[0] = list[i].rows[3] - dx / d * 1.3f, feet[2] = list[i].rows[11] - dz / d * 1.3f;
						pitch = atan2f(list[i].rows[7] - feet[1] - eye, 1.3f);
					}
				NEXT(14); break; }
			case 19: shot("aim"); mark("aim"); down = KEY_R; NEXT(16); break;
			case 20: shot("took"); mark("took"); pitch = -0.1f; NEXT(6); break;
			case 21: down = KEY_L; NEXT(3); break;
			case 22: shot("threw"); mark("threw"); set.foes = FOES_MIXED; set.layout = 0; set.weapon = IT_SHOTGUN; set.endless = 1; restart = true; NEXT(60); break;
			case 23: case 26: {
				float nearest = 1e9f;
				for (int i = 0; i < MAX_ENEMIES; i++) {
					Pose pose;
					float q[3], eyaw, appear;
					if (!game_enemy(i, &pose, q, &eyaw, &appear) || appear < 1) continue;
					float ax = q[0] - feet[0], az = q[2] - feet[2], d = hypotf(ax, az);
					if (d < nearest) nearest = d, yaw = atan2f(-ax, -az), pitch = atan2f(q[1] + 1.1f - feet[1] - eye, d);
				}
				NEXT(3); break; }
			case 24: shot("enemies"); mark("enemies"); down = KEY_R; NEXT(3); break;
			case 25: shot("shot"); mark("shot"); NEXT(10); break;
			case 27: shot("enemies2"); mark("enemies2"); down = KEY_START; NEXT(8); break;
			case 28: shot("p_input"); down = KEY_R; NEXT(8); break;
			case 29: shot("p_gfx"); down = KEY_R; NEXT(8); break;
			case 30: shot("p_audio"); down = KEY_R; NEXT(8); break;
			case 31: shot("p_test"); down = KEY_R; NEXT(8); break;
			case 32: shot("p_files"); down = KEY_B; mark("pages"); NEXT(8); break;
			case 33: set.foes = FOES_PISTOLS; set.weapon = IT_PISTOL; restart = true; NEXT(50); break;
			case 34: game_stress(); NEXT(40); break;
			case 35: shot("g_plain"); mark("plain"); set.corners = 1; NEXT(8); break;
			case 36: shot("g_corners"); mark("corners"); set.aa = 1; NEXT(12); break;
			case 37: shot("g_aa"); mark("aa"); set.vignette = 1; set.haze = 1; NEXT(12); break;
			case 38: shot("g_all"); mark("all"); set.aa = 0; set.hires = 1; NEXT(12); break;
			case 39: shot("g_wide"); mark("wide"); set.hires = 0; NEXT(8); break;
			case 40: for (int i = 0; i < MAX_ENEMIES; i++) game_break(i, cam); NEXT(6); break;
			case 41: shot("broken"); mark("broken"); NEXT(100); break;
			case 42: shot("word"); mark("word"); NEXT(2); break;
			default: mark("done"); quit = true; break;
			}
		}
''')
# fast runs: a fixed 1/30 s step, and nothing is drawn except on the frames that get photographed
sub("if (dt > 0.1f) dt = 0.1f;", "if (dt > 0.1f) dt = 0.1f;\n\t\tdt = 1 / 30.0f;")
sub("if (stressT < 0) crt = CRT_TIME;", "if (stressT < 0) crt = step == 12 ? CRT_TIME : 0;")
sub("\t\tC3D_FrameBegin(C3D_FRAME_SYNCDRAW);\n\t\tndyn", "\t\tif (wait <= 2) {\n\t\tC3D_FrameBegin(C3D_FRAME_SYNCDRAW);\n\t\tndyn")
sub("\t\tC3D_FrameEnd(0);\n", "\t\tC3D_FrameEnd(0);\n\t\t} else gspWaitForVBlank();\n")
sub("case 12: pitch = -0.55f; NEXT(30); break;", "case 12: shot(\"crt\"); mark(\"crt\"); pitch = -0.55f; NEXT(60); break;")
sub("NEXT(k >= IT_PISTOL && k <= IT_RIFLE ? 2 : 1)", "NEXT(k == IT_PISTOL ? 5 : k == IT_SHOTGUN || k == IT_RIFLE ? 2 : k == IT_FIST ? 5 : 4)")
open(p, "w").write(s)
