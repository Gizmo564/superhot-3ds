// The two walks through cyberspace, after piCyberSpace1_EFlowControlVariant_0 and _1, APPshaping2 and APProar
#include "walk.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui.h"
#include "world.h"

#define EYE 1.6f
#define SPEED 3.0f
enum { AUTO, WALK, CAGE, SHAPING, ROAR, BLACK, POPUP, TALK, LEAVE, DONE };

typedef struct { float z, delay, seconds; char style, fired; char text[64]; } Trigger;
typedef struct { char style; float at, seconds; const char *text; } Note; // `at`: walk time it appears
#define NOTES 8

static Trigger trigger[24];
static int ntriggers;
static char line[12][64];
static Note note[NOTES];
static int which, phase, step;
static float feet[3], yaw, pitch, now, t, flash, hinted;

// APProar's timeline: S and H wait for that button, n makes the noise louder, w waits, 2 3 4 bring in a text
// behind it, c is where a wrong button sends you back to
static char roar[200];
static int level, levels, restart, restartLevel, fill;
static bool wasSuper;
static float pulse, wrong;

static void post(char style, float delay, float seconds, const char *text) {
	int k = 0;
	for (int i = 1; i < NOTES; i++)
		if (note[i].at + note[i].seconds < note[k].at + note[k].seconds) k = i;
	note[k] = (Note){style, now + delay, seconds, text};
}
static float typed(const char *text) { return strlen(text) * 0.05f + 3; }

static void load_text(void) {
	ntriggers = 0;
	memset(line, 0, sizeof line);
	FILE *f = fopen("romfs:/story/walk.txt", "r");
	if (!f) return;
	char row[128];
	while (fgets(row, sizeof row, f)) {
		row[strcspn(row, "\n")] = 0;
		Trigger *g = &trigger[ntriggers];
		int k, from = 0;
		if (ntriggers < 24 && sscanf(row, "T %f %c %f %f %n", &g->z, &g->style, &g->delay, &g->seconds, &from) == 4 && from) {
			snprintf(g->text, sizeof g->text, "%s", row + from);
			g->fired = 0;
			ntriggers++;
		} else if (sscanf(row, "S %d %n", &k, &from) == 1 && from && k >= 0 && k < 12)
			snprintf(line[k], sizeof line[k], "%s", row + from);
	}
	fclose(f);
}

static void go(int next) {
	phase = next;
	t = 0;
	step = 0;
}

void walk_begin(int w) {
	which = w;
	load_text();
	memset(note, 0, sizeof note);
	now = 0, flash = 0, hinted = 0;
	pitch = 0, yaw = 0;
	static const char round[] = "SnwH3nwSnwH4nwSnwH2nw";
	snprintf(roar, sizeof roar, "nnwSwHwSwHw2nc%s%s%s%sSnw!", round, round, round, round);
	levels = 0;
	for (const char *p = roar; *p; p++) levels += *p == 'n';
	if (which == 0) {
		feet[0] = -16, feet[1] = 0, feet[2] = 64;
		go(AUTO);
		walk_sound("cy_in", 0, 1, 1);
	} else {
		feet[0] = -16, feet[1] = 0, feet[2] = -205.8f;
		go(BLACK);
		walk_sound("cy_last", 0, 0.5f, 1);
	}
	world_set_doors(false);
}

// forward, but only where there is floor to stand on
static void move(float side, float ahead, float dt) {
	float sy = sinf(yaw), cy = cosf(yaw), dx = (-sy * ahead + cy * side) * SPEED * dt, dz = (-cy * ahead - sy * side) * SPEED * dt;
	for (int axis = 0; axis < 3; axis++) { // both at once, else slide along one
		float p[3] = {feet[0], feet[1] + 0.3f, feet[2]}, y; // a little high, to take the steps
		world_move(p, axis == 2 ? 0 : dx, axis == 1 ? 0 : dz);
		float probe[3] = {p[0], feet[1] + 0.7f, p[2]};
		if (world_ground(probe, &y) && fabsf(y - feet[1]) < 0.8f) {
			feet[0] = p[0], feet[1] = y, feet[2] = p[2];
			return;
		}
	}
}

static void triggers(void) {
	for (int i = 0; i < ntriggers; i++) {
		Trigger *g = &trigger[i];
		if (g->fired || feet[2] > g->z + 0.5f) continue;
		g->fired = 1;
		if (g->style == 'F') { // words one after the other, as large as they will go
			post('F', g->delay, g->seconds, g->text);
		} else if (g->style == 'V') post('V', g->delay, g->seconds, g->text);
		else {
			post(g->style, g->delay, typed(g->text), g->text);
			if (g->style == 'P') walk_sound("cy_ping", 1, 0.6f, 1);
		}
	}
}

// ---- the button drill ----
static void roar_step(u32 down, float dt) {
	pulse -= pulse * dt * 3;
	walk_tune(2, fmaxf(0.05f, level / (float)levels), 0.5f + level / (float)levels);
	if (wrong > 0) {
		if ((wrong -= dt) <= 0) step = restart, level = restartLevel, t = 0;
		return;
	}
	t += dt;
	switch (roar[step]) {
	case 'S':
	case 'H': {
		u32 right = roar[step] == 'S' ? KEY_A : KEY_X, other = roar[step] == 'S' ? KEY_X : KEY_A;
		if (down & right) {
			wasSuper = roar[step] == 'S';
			walk_sound(wasSuper ? "super" : "hot", wasSuper ? 0 : 1, 1, 1);
			fill = -1, flash = 0.25f, pulse = 1, step++, t = 0;
		} else if (down & other) walk_sound("cy_wrong", 1, 1, 1), flash = 0.25f, wrong = 0.2f;
		break;
	}
	case 'n': level++, step++, t = 0; break;
	case 'w': if (t >= 0.2f) step++, t = 0; break;
	case '2': case '3': case '4': fill = roar[step] - '0', step++, t = 0; break;
	case 'c': restart = ++step, restartLevel = level, t = 0; break;
	case '!':
		if (!flash && t < dt * 1.5f) flash = 0.5f;
		if (t >= 0.5f) {
			walk_silence(2);
			walk_sound("cy_denied", 0, 1, 1);
			go(DONE);
		}
		break;
	}
}

bool walk_step(u32 down, u32 held, float button, float dt, float side, float ahead, float dyaw, float dpitch, WalkView *v) {
	now += dt;
	if (flash > 0) flash = fmaxf(0, flash - dt);
	bool look = phase != AUTO && !(phase == BLACK || phase == POPUP);
	if (look) {
		if (phase != ROAR) { // there A and X are the two words
			dyaw += button * (!!(held & KEY_Y) - !!(held & KEY_A));
			dpitch += button * (!!(held & KEY_X) - !!(held & KEY_B));
		}
		yaw += dyaw;
		pitch = fminf(1.4f, fmaxf(-1.4f, pitch + dpitch));
	}
	switch (phase) {
	case AUTO: { // carried down the corridor, slowing over the last 15 m
		float left = feet[2] - -119.1f, pace = 12 * fminf(1, fmaxf(0.15f, left / 15));
		feet[2] -= pace * dt;
		triggers();
		if (left < 0.05f) {
			walk_silence(0);
			walk_sound("cy_arrive", 0, 1, 1);
			hinted = now + 8;
			go(WALK);
		}
		break;
	}
	case WALK:
		move(side, ahead, dt);
		triggers();
		if (feet[2] <= -206) { // the cage shuts behind you
			walk_sound("cy_close", 0, 1, 1);
			walk_sound("cy_wind", 2, 0.1f, 1);
			go(CAGE);
		}
		break;
	case CAGE:
		t += dt;
		if (step == 0 && t > 3.6f) post('P', 0, 6, line[0]), walk_sound("cy_ping", 1, 0.6f, 1), step++;
		if (step == 1 && t > 10.35f) post('P', 0, 6, line[1]), walk_sound("cy_ping", 1, 0.6f, 1), step++;
		if (step == 2 && t > 18.1f) walk_silence(2), walk_sound("cy_shape", 0, 0.5f, 1), go(SHAPING);
		break;
	case SHAPING:
		t += dt;
		if (t > 33 * 13 * 0.016f) { // APPshaping2: a column every 25 steps at two steps a frame, until the 33rd
			walk_silence(0);
			walk_sound("cy_shaped", 0, 1, 1);
			walk_sound("cy_roar", 2, 0.05f, 0.5f);
			level = 0, restart = 0, restartLevel = 0, fill = -1, wrong = 0, pulse = 0, wasSuper = false;
			go(ROAR);
		}
		break;
	case ROAR: roar_step(down, dt); break;
	case BLACK:
		t += dt;
		if (t > 3) post('B', 0, 6.5f, line[8]), walk_sound("cy_ping", 1, 0.6f, 1), go(POPUP);
		break;
	case POPUP:
		t += dt;
		if (t > 7) {
			walk_sound("cy_appear", 0, 1, 1);
			walk_sound("cy_wind", 2, 0.1f, 1);
			pitch = 0.17f, flash = 0.3f; // at the light above the door
			go(TALK);
		}
		break;
	case TALK:
		move(side, ahead, dt);
		t += dt;
		if (step == 0 && t > 20) post('P', 0, 7, line[9]), walk_sound("cy_ping", 1, 0.6f, 1), step++;
		if (step == 1 && t > 30) post('P', 0, 7, line[10]), walk_sound("cy_ping", 1, 0.6f, 1), step++;
		if (step == 2 && t > 37.5f) {
			world_set_doors(true);
			walk_sound("cy_open", 0, 1, 1);
			flash = 0.3f;
			go(LEAVE);
		}
		break;
	case LEAVE:
		move(side, ahead, dt);
		if (feet[2] <= -242) go(DONE);
		break;
	case DONE: t += dt; break;
	}
	v->eye[0] = feet[0], v->eye[1] = feet[1] + EYE, v->eye[2] = feet[2];
	v->yaw = yaw, v->pitch = pitch;
	v->door = !(which == 1 && phase == LEAVE);
	v->back = which == 1 || phase >= CAGE;
	v->light = which == 1 && phase == LEAVE;
	v->show = !(phase == BLACK || phase == POPUP || phase == DONE);
	bool over = phase == DONE && t > (which ? 0.5f : 1.5f);
	if (over) walk_silence(0), walk_silence(1), walk_silence(2);
	return over;
}

// ---- drawing ----
static void boxed(int row, u32 color, const char *text, int shown) {
	// wrapped to 44 cells, centred, on black
	char rows[4][48];
	int n = 0, widest = 0;
	const char *p = text;
	while (*p && n < 4) {
		int len = strlen(p);
		if (len > 44) {
			len = 44;
			while (len > 0 && p[len] != ' ') len--;
			if (!len) len = 44;
		}
		snprintf(rows[n], sizeof rows[n], "%.*s", len, p);
		if (len > widest) widest = len;
		p += len;
		while (*p == ' ') p++;
		n++;
	}
	if (row < 0) row = (15 - n) / 2;
	ui_fill((25 - widest / 2 - 1) * 8, row * 16 - 4, (widest + 2) * 8, n * 16 + 8, UI_BLACK);
	ui_fill((25 - widest / 2 - 1) * 8, row * 16 - 4, (widest + 2) * 8, 1, color);
	ui_fill((25 - widest / 2 - 1) * 8, (row + n) * 16 + 3, (widest + 2) * 8, 1, color);
	for (int i = 0; i < n && shown > 0; shown -= strlen(rows[i++]))
		ui_text(25 - (int)strlen(rows[i]) / 2, row + i, color, "%.*s", shown, rows[i]);
}

// words as large as fit, each one in turn
static void figlet(const char *text, float age, float each) {
	const char *p = text;
	for (int k = (int)(age / each); k > 0 && p; k--) p = strchr(p, ' '), p = p ? p + 1 : NULL;
	if (!p) return;
	int len = strcspn(p, " "), scale = len ? 360 / (len * 8) : 1;
	if (scale > 6) scale = 6;
	for (int i = 0; i < len; i++) ui_big(200 - len * 4 * scale + i * 8 * scale, 120 - 8 * scale, p[i], scale, UI_WHITE);
}

static void draw_notes(void) {
	for (int i = 0; i < NOTES; i++) {
		const Note *n = &note[i];
		float age = now - n->at;
		int words = 1;
		for (const char *p = n->text; p && *p; p++) words += *p == ' ';
		float lasts = n->style == 'F' ? n->seconds * words : n->seconds;
		if (!n->text || age < 0 || age > lasts) continue;
		if (n->style == 'F') figlet(n->text, age, n->seconds);
		else if (n->style == 'V') // from both sides, all the way down
			for (int row = 0; row < 15; row += 3) {
				int len = strlen(n->text);
				ui_fill(0, row * 16, len * 8 + 8, 16, UI_BLACK), ui_fill(392 - len * 8, row * 16 + 16, len * 8 + 8, 16, UI_BLACK);
				ui_text(0, row, UI_RED, "%s", n->text), ui_text(50 - len, row + 1, UI_RED, "%s", n->text);
			}
		else boxed(n->style == 'P' ? 11 : -1, n->style == 'R' ? UI_RED : UI_WHITE, n->text, (int)(age * 25) + 1);
	}
}

static void glitch(int x, int y, u32 color) {
	static unsigned seed = 7;
	seed = seed * 1103515245 + 12345;
	ui_small(x, y, 33 + (seed >> 16) % 94, color);
}

static void draw_shaping(void) { // two fronts of scrambled letters close over the view, each with a tail
	int steps = (int)(t / 0.016f * 2);
	for (int back = 0; back < 24; back++) {
		int s = steps - back;
		if (s < 0) break;
		int col = s / 25, row = s % 25;
		if (col >= WALK_COLS / 2 + 2 || row >= WALK_ROWS) continue;
		glitch(col * 400 / 64, row * 10, UI_WHITE);
		glitch((63 - col) * 400 / 64, (23 - row) * 10, UI_WHITE);
	}
	int done = steps / 25;
	if (done > 30) done = 32;
	ui_fill(0, 0, done * 400 / 64, 240, UI_BLACK);
	ui_fill(400 - done * 400 / 64, 0, done * 400 / 64, 240, UI_BLACK);
}

static void draw_roar(void) {
	static const char *const blocks = "#%@=+*:.";
	const char *behind = fill > 0 ? line[fill == 2 ? 2 : fill == 3 ? 3 : 4] : "";
	int blen = strlen(behind);
	float noise = level / (float)levels;
	noise += sinf(now) * 0.1f * noise;
	for (int j = 0; j < 12; j++)
		for (int side = 0; side < 2; side++) {
			int y = side ? 12 - j : 10 + j;
			if (y < 0 || y >= WALK_ROWS) continue;
			float soft = fmaxf(0.5f, j * (0.3f - noise * 0.299f));
			int half = (int)(pulse * 20 / soft + 32 * noise);
			if (half > 32) half = 32;
			for (int i = 0; i < half; i++) {
				char c = blen && !wasSuper ? behind[(y * 64 + i) % blen] : blocks[(y + (int)(now * 60)) % 8];
				bool edge = i > half - 4;
				for (int dir = -1; dir <= 1; dir += 2) {
					int x = (32 + dir * i) * 400 / 64;
					if (edge) ui_fill(x, y * 10, 6, 9, UI_WHITE);
					else if (c != ' ') ui_fill(x, y * 10, 6, 9, UI_BLACK), ui_small(x, y * 10, c, UI_WHITE);
				}
			}
		}
	if (blen && !wasSuper && level < 4) boxed(-1, UI_WHITE, behind, 99);
	if ((roar[step] == 'S' || roar[step] == 'H') && t > 1 && wrong <= 0) boxed(7, UI_WHITE, line[roar[step] == 'S' ? 5 : 6], 99);
}

void walk_draw(const u8 grid[WALK_ROWS][WALK_COLS], const u8 red[WALK_ROWS][WALK_COLS]) {
	ui_begin(GFX_TOP);
	if (phase == DONE) {
		if (which == 0) ui_center(7, UI_WHITE, "LOADING...");
	} else if (!(phase == BLACK || phase == POPUP)) ui_cells(&grid[0][0], &red[0][0]);
	if (phase == SHAPING) draw_shaping();
	if (phase == ROAR) draw_roar();
	draw_notes();
	if (phase == WALK && now < hinted) boxed(13, UI_GREY, line[7], 99);
	if (flash > 0) ui_fill(0, (int)(flash * 400) % 40, 400, 3, UI_RED), ui_fill(0, 120 + (int)(flash * 900) % 90, 400, 2, UI_RED);
	ui_end();

	ui_begin(GFX_BOTTOM);
	ui_frame("piOS");
	ui_center(5, UI_WHITE, phase == ROAR ? "A  SUPER      X  HOT" : phase == AUTO || phase == BLACK || phase == POPUP ? "" : "circle pad to walk");
	ui_center(11, UI_GREY, "START to skip");
	ui_end();
}
