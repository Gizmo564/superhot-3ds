#include "gametext.h"
#include "story.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui.h"
#include "walk.h"

#define TICK 0.035f  // the game's time for one letter
#define BURST 3      // letters for one press when you are the one typing
#define MAX_TEXT 480
#define MAX_SAID 24

// words with the game's ^ codes taken out, keeping what they asked for
typedef struct {
	char c[MAX_TEXT];
	u8 red[MAX_TEXT];
	float wait[MAX_TEXT]; // before the letter
	int n, shown;
	float clock;
	bool frameRed;
} Line;

// one thing said: a chat window, or a line on the black screen
typedef struct {
	Line line;
	char who; // T them, M you, P printed, R you (on the black screen), Q chat over
} Said;

static char *script, *at, *pictureFile;
static Said said[MAX_SAID];
static int nsaid, blink;
static char cmd, arg[MAX_TEXT], refusal[64];
static float t, refused;
static bool chat;
static char **roll; // the credits
static FILE *tunnel;
static int nroll;

static char *load(const char *path) {
	FILE *f = fopen(path, "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	rewind(f);
	char *s = malloc(n + 1);
	if (s) s[fread(s, 1, n, f)] = 0;
	fclose(f);
	return s;
}

static void parse(Line *l, const char *s) {
	memset(l, 0, sizeof *l);
	float wait = 0, slow = 1;
	bool red = false;
	while (*s && l->n < MAX_TEXT - 1) {
		if (*s == '^' && s[1]) {
			char k = s[1], v = s[2];
			s += 2;
			if (k == 'W') wait += (v - '0') * 10 * TICK, s++;
			else if (k == 'w') wait += (v - '0') * TICK, s++;
			else if (k == 'M') slow = v - '0', s++;
			else if (k == 'C') red = v == 'r', s++;
			else if (k == 'F') l->frameRed = v == 'r', s++;
			else if (k == 'H') slow = 0.05f;
			else if (k == 'm') s++;
			continue;
		}
		l->c[l->n] = *s;
		l->red[l->n] = red;
		l->wait[l->n] = wait + TICK * (slow > 0 ? slow : 1) * (strchr(".!?,", *s) ? 5 : 1);
		wait = 0;
		l->n++;
		s++;
	}
}

static bool done(const Line *l) { return l->shown >= l->n; }
static void run(Line *l, float dt) {
	l->clock += dt;
	while (l->shown < l->n && l->clock >= l->wait[l->shown]) l->clock -= l->wait[l->shown], l->shown++;
}

// the game's fly through its ASCII tunnel: a piece of its recording, along its own curve
#define CELLS (64 * 24)
static bool draw_tunnel(float time, const char *way) { // "in", "out", or "short" (INTERtunnelsIn)
	bool out = !strcmp(way, "out"), brief = !strcmp(way, "short");
	static u8 frame[CELLS];
	float length = out ? 3 : brief ? 1 : 6, p = fminf(1, time / length);
	// the curves are Unity's: ends 0 and 1, with these slopes
	float m0 = out ? 2 : brief ? 0.5196f : 0.04f, m1 = out ? 0 : brief ? 1.3605f : 2, p2 = p * p, p3 = p2 * p;
	float along = (p3 - 2 * p2 + p) * m0 + (3 * p2 - 2 * p3) + (p3 - p2) * m1;
	float at = out ? 0.9f * 1546 - 1547 * (0.9f - 0.588f) * along : brief ? 1547 * (0.588f + (0.731f - 0.588f) * along) : 1547 * (0.565f + (0.89f - 0.565f) * along);
	if (!tunnel) tunnel = fopen("romfs:/story/tunnel.bin", "rb");
	if (!tunnel) return true;
	fseek(tunnel, ((int)at - 874) * CELLS, SEEK_SET);
	if (fread(frame, CELLS, 1, tunnel) == 1)
		for (int j = 0; j < 24; j++)
			for (int i = 0; i < 64; i++) {
				u32 v = frame[j * 64 + i] * 7 / 8; // the game's dithered block is a little darker than solid
				if (v) ui_fill(i * 400 / 64, j * 10, (i + 1) * 400 / 64 - i * 400 / 64, 10, v | v << 8 | v << 16);
			}
	// going in ends in a white flash
	if (!out && time > length) ui_fill(0, 0, 400, 240, 0xFFFFFF);
	return time > length + (out ? 0 : 0.25f);
}

static Said *say(char who, const char *words) {
	if (nsaid == MAX_SAID) memmove(said, said + 1, sizeof said - sizeof said[0]), nsaid--;
	Said *s = &said[nsaid++];
	parse(&s->line, words);
	s->who = who;
	return s;
}

static void next(void) {
	t = 0;
	cmd = 0;
	while (*at) {
		char *end = strchr(at, '\n');
		int len = end ? end - at : (int)strlen(at);
		char letter = len ? at[0] : 0;
		snprintf(arg, sizeof arg, "%.*s", len > 2 ? len - 2 : 0, at + 2);
		at += len + (end ? 1 : 0);
		if (!letter) continue;
		if (letter == 'N') { snprintf(refusal, sizeof refusal, "%.60s", arg); continue; }
		if (letter == 'C') { chat = true; nsaid = 0; refusal[0] = 0; continue; }
		if (letter == 'L') { chat = false; nsaid = 0; continue; }
		if (letter == 'K') { nsaid = 0; continue; }
		if (letter == 'D') { // the rest, up to the closing words, is the credits
			static char *rows[2500];
			roll = rows;
			nroll = 0;
			while (*at && nroll < 2500 && strncmp(at, "G ", 2)) {
				char *e = strchr(at, '\n');
				rows[nroll++] = at;
				if (!e) { at += strlen(at); break; }
				*e = 0;
				at = e + 1;
			}
		}
		if (letter == 'm') { // there at once
			Said *m = say('M', arg);
			m->line.shown = m->line.n;
			continue;
		}
		if (letter == 'o') { // only the last thing said stays up
			if (nsaid) said[0] = said[nsaid - 1], nsaid = 1;
			continue;
		}
		if (letter == 'b') walk_sound("cy_boot", 0, 1, 1);
		if (letter == 'y') say('y', arg); // a new message, in a window of its own
		if (letter == 'z') walk_sound(arg, 1, 1, 1);
		if (letter == 'D') music_start("credits");
		else if (letter == 'H') music_start(!strcmp(arg, "out") ? "tunnelout" : !strcmp(arg, "short") ? "tunnelshort" : "tunnelin");
		else music_stop();
		cmd = letter;
		if (letter == 'T' || letter == 'M' || letter == 'P' || letter == 'R') say(letter, arg);
		if (letter == 'O' && nsaid) { // your words turn red, then become something else
			said[nsaid - 1].line.frameRed = true;
			memset(said[nsaid - 1].line.red, 1, sizeof said[0].line.red);
		}
		if (letter == 'Q') say('Q', GT_3)->line.shown = MAX_TEXT;
		return;
	}
}

int story_walk(void) { return atoi(arg); }
void story_walked(void) { next(); }

static bool play_script(void) {
	if (!script) return false;
	at = script;
	nsaid = 0;
	chat = false;
	refusal[0] = 0;
	refused = 0;
	next();
	return true;
}
static bool play(const char *path) {
	free(script);
	script = load(path);
	return play_script();
}

// what a level launched from the menu flies in through, when no scene leads into it
bool story_tunnel(void) {
	free(script);
	script = strdup("H short\n");
	return play_script();
}

bool story_out(void) {
	free(script);
	script = strdup("H out\n");
	return play_script();
}

static bool scene(const char *folder, int level) {
	char path[48];
	snprintf(path, sizeof path, "romfs:/%s/%02d.txt", folder, level);
	return play(path);
}
bool story_open(int before) { return scene("story", before); }
bool story_secret(int level) { return scene("secret", level); }

// ---- drawing: the top screen is 50 by 15 ----

// word wrap; row[i] and col[i] say where each letter goes. Returns the number of rows.
static int wrap(const Line *l, int width, u8 *row, u8 *col, int *widest) {
	int r = 0, c = 0, most = 0;
	for (int i = 0; i < l->n; i++) {
		if (l->c[i] != ' ' && (i == 0 || l->c[i - 1] == ' ')) {
			int w = 0;
			while (i + w < l->n && l->c[i + w] != ' ') w++;
			if (c && c + w > width && w <= width) r++, c = 0;
		}
		if (c >= width && l->c[i] != ' ') r++, c = 0; // a space may hang off the end
		row[i] = r, col[i] = c++;
		if (c > most && c <= width) most = c;
	}
	if (widest) *widest = most;
	return r + 1;
}

static void words(const Line *l, int x, int y, const u8 *row, const u8 *col, u32 plainColor, bool caret) {
	for (int i = 0; i < l->n && i < l->shown; i++)
		if (y + row[i] >= 0 && y + row[i] < 15) ui_text(x + col[i], y + row[i], l->red[i] ? UI_RED : plainColor, "%c", l->c[i]);
	if (caret && !done(l) && (blink / 16 & 1) && l->shown < l->n) {
		int i = l->shown;
		if (y + row[i] >= 0) ui_fill((x + col[i]) * 8, (y + row[i]) * 16 + 13, 8, 2, UI_WHITE);
	}
}

static void box(int x, int y, int w, int h, u32 color) { // in cells; the lines run down the middle of the border cells
	int l = x * 8 + 3, r = (x + w) * 8 - 4, u = y * 16 + 7, d = (y + h) * 16 - 9;
	ui_fill(l + 1, u + 1, r - l - 1, d - u - 1, UI_BLACK);
	ui_fill(l, u, r - l, 1, color), ui_fill(l, d, r - l, 1, color);
	ui_fill(l, u, 1, d - u, color), ui_fill(r, u, 1, d - u + 1, color);
}

static void center(int y, u32 color, const char *text, bool framed) {
	int w = strlen(text);
	if (framed) box(25 - w / 2 - 2, y - 1, w + 4, 3, color);
	ui_text(25 - w / 2, y, color, "%s", text);
}

static void draw_chat(void) {
	static u8 row[MAX_TEXT], col[MAX_TEXT];
	int height[MAX_SAID], total = 0;
	for (int i = 0; i < nsaid; i++) height[i] = wrap(&said[i].line, 33, row, col, NULL) + 2, total += height[i];
	int y = total > 13 ? 14 - total : 1;
	for (int i = 0; i < nsaid; y += height[i++]) {
		if (y + height[i] <= 1) continue;
		Said *s = &said[i];
		int widest, h = wrap(&s->line, 33, row, col, &widest) + 2, w = widest + 2;
		int x = s->who == 'Q' ? 25 - w / 2 : s->who == 'M' ? 2 : 48 - w;
		box(x, y, w, h, s->line.frameRed ? UI_RED : UI_GREY);
		words(&s->line, x + 1, y + 1, row, col, s->who == 'Q' ? UI_GREY : UI_WHITE, s->who == 'M');
	}
	// the window's own border goes on top of whatever has scrolled up under it
	ui_fill(0, 0, 400, 16, UI_BLACK);
	ui_fill(0, 224, 400, 16, UI_BLACK);
	ui_rule(0), ui_rule(14);
	ui_fill(3, 8, 1, 224 - 16, UI_GREY), ui_fill(395, 8, 1, 224 - 16, UI_GREY);
	ui_fill(24, 0, 80, 16, UI_BLACK);
	ui_text(4, 0, UI_WHITE, "guruCHAT");
}

static void draw_lab(void) {
	static u8 row[MAX_TEXT], col[MAX_TEXT];
	int height[MAX_SAID], total = 0;
	for (int i = 0; i < nsaid; i++) height[i] = wrap(&said[i].line, 46, row, col, NULL) + (said[i].who == 'R' ? 2 : 0), total += height[i];
	int y = total > 14 ? 14 - total : (15 - total) / 2;
	for (int i = 0; i < nsaid; y += height[i++]) {
		int widest;
		wrap(&said[i].line, 46, row, col, &widest);
		bool framed = said[i].who == 'R';
		int x = 25 - widest / 2;
		if (framed) box(x - 1, y, widest + 2, height[i], said[i].line.frameRed ? UI_RED : UI_GREY);
		words(&said[i].line, x, y + framed, row, col, UI_WHITE, framed);
	}
}

// a picture made of letters, shown from its row `from`, revealed up to `upto` rows
static void picture(const char *art, int from, int upto) {
	int row = 0, x = 0, wide = 0;
	for (const char *p = art; *p; p++)
		if (*p == '\n') x = 0; else if (++x > wide) wide = x;
	int left = (400 - wide * 6) / 2, top = upto * 10 < 240 ? (240 - upto * 10) / 2 : 0;
	x = 0;
	for (const char *p = art; *p; p++) {
		if (*p == '\n') { row++, x = 0; continue; }
		if (row >= from && row < upto && row - from < 24) ui_small(left + x * 6, top + (row - from) * 10, *p, UI_WHITE);
		x++;
	}
}
static int rows_of(const char *art) {
	int n = 0;
	while (*art) n += *art++ == '\n';
	return n;
}

static void hint(const char *a, const char *b, const char *c) {
	ui_begin(GFX_BOTTOM);
	ui_frame("piOS");
	ui_center(5, UI_WHITE, a);
	ui_center(7, UI_GREY, b);
	if (refused > 0) ui_center(11, UI_RED, refusal);
	else ui_center(11, UI_GREY, c);
	ui_end();
}

int story_step(u32 down, float dt) {
	const u32 keys = KEY_A | KEY_B | KEY_X | KEY_Y | KEY_L | KEY_R | KEY_DUP | KEY_DDOWN | KEY_DLEFT | KEY_DRIGHT | KEY_TOUCH;
	blink++;
	t += dt;
	if (refused > 0) refused -= dt;
	if (down & KEY_START) return STORY_LEVEL; // skips the whole scene (ours, for testing)
	if (chat && (down & KEY_B)) {
		if (refusal[0]) refused = 2;
		else return STORY_LEVEL; // GT_4
		down &= ~KEY_B;
	}

	Said *s = nsaid ? &said[nsaid - 1] : NULL;
	bool on = false; // this command is over
	const char *help = "", *small = chat && !refusal[0] ? "B leave chat" : "";

	if (refused > 0 && !chat) refused = 0;
	ui_begin(GFX_TOP);
	if (cmd == 'H') {
		on = draw_tunnel(t, arg) || (t > 0.5f && (down & KEY_A));
		if (on) { if (tunnel) fclose(tunnel), tunnel = NULL; }
		small = "A to skip";
	} else if (cmd == 'D') {
		// the credits roll up; A hurries them
		float row = (t - 2) * 3;
		int first = row > 0 ? (int)row : 0;
		for (int i = 0; i < 24; i++) {
			if (first + i >= nroll) break;
			const char *line = roll[first + i];
			if (line[0] == 'w' || line[0] == 'p' || line[0] == 'o') { const char *eq = strchr(line, '='); if (eq && eq - line < 7) line = eq + 1; }
			int len = strlen(line), cut = len > 66 ? (len - 66) / 2 : 0;
			for (int k = cut; k < len && k < cut + 66; k++) ui_small(len > 66 ? 2 + (k - cut) * 6 : (400 - len * 6) / 2 + k * 6, i * 10, line[k], UI_WHITE);
		}
		if (hidKeysHeld() & KEY_A) t += dt * 10;
		on = first >= nroll;
		help = "CREDITS", small = "hold A to hurry";
	} else if (cmd == 'B') {
		if (!pictureFile) pictureFile = load("romfs:/story/BrainFilled.art");
		int n = pictureFile ? rows_of(pictureFile) : 0;
		if (pictureFile) picture(pictureFile, 0, t / 3 * n < n ? (int)(t / 3 * n) : n);
		on = t > 5 || !pictureFile;
		if (on) free(pictureFile), pictureFile = NULL;
	} else if (cmd == 'b') { // piOS coming up broken (APPbootscreen)
		static const char *const rows[] = {"Initializing piOS v2.1.01p", "", "Disk check:        failed.", "Memory check:      failed.",
		                                   "VR gear check:     okay.", "Network check:     okay."};
		for (int i = 0; i < 6 && t > i * 0.6f; i++) ui_text(2, 1 + i, i == 2 || i == 3 ? UI_RED : UI_WHITE, "%s", rows[i]);
		if (t > 4) {
			if (t - dt <= 4) walk_sound("cy_logo", 0, 1, 1);
			unsigned seed = 11 + (int)(t * 8);
			for (int y = 0; y < 60 && t > 4 + y * 0.02f; y++) // the logo will not come through
				for (int x = 0; x < 30; x++) {
					seed = seed * 1103515245 + 12345;
					if ((seed >> 20) % 5 < 3) ui_small(110 + x * 6, 120 + (y % 10) * 9, 33 + (seed >> 16) % 94, UI_WHITE);
				}
		}
		on = t > 7;
		small = "";
	} else if (cmd == 'y') {
		static u8 row[MAX_TEXT], col[MAX_TEXT];
		int widest, h = wrap(&s->line, 35, row, col, &widest);
		run(&s->line, dt);
		int x = 25 - widest / 2, y = 7 - h / 2;
		box(x - 1, y - 1, widest + 2, h + 2, UI_GREY);
		words(&s->line, x, y, row, col, UI_WHITE, false);
		ui_fill(x * 8 - 4, (y - 1) * 16, 96, 16, UI_BLACK);
		ui_text(x, y - 1, UI_WHITE, "NEW MESSAGE");
		on = done(&s->line) && (down & keys);
		small = done(&s->line) ? "any button" : "";
	} else if (chat) draw_chat();
	else draw_lab();

	switch (cmd) {
	case 'I': case 'F': // something has arrived
		if (blink / 12 & 1 || t > 1.2f) center(7, cmd == 'F' ? UI_RED : UI_WHITE, arg, true);
		on = t > 2 || (t > 0.3f && (down & KEY_A));
		break;
	case 'T': case 'P':
		run(&s->line, dt);
		if (done(&s->line)) on = t > 0.5f;
		if (down & KEY_A) s->line.shown = s->line.n;
		break;
	case 'M': case 'R':
		if (!done(&s->line)) {
			if (down & keys) s->line.shown += BURST;
			if (s->line.shown > s->line.n) s->line.shown = s->line.n;
			help = GT_5;
		} else {
			help = "A to send";
			on = (down & (KEY_A | KEY_TOUCH)) != 0;
		}
		break;
	case 'O':
		on = t > 0.5f;
		if (on) { // swap the red words for the others
			parse(&s->line, arg);
			s->line.shown = s->line.n;
		}
		break;
	case 'W': on = t >= atof(arg); break;
	case 'Q': on = t > 1.75f; break;
	case 'U': {
		int got = t / 3 * 30;
		box(8, 5, 34, 5, UI_WHITE);
		ui_text(10, 6, UI_WHITE, "%s", got < 30 ? "RECEIVING FILES" : GT_6);
		ui_fill(80, 7 * 16 + 4, (got < 30 ? got : 30) * 8, 8, UI_WHITE);
		Line note;
		parse(&note, arg);
		ui_text(10, 8, UI_GREY, "%.*s", note.n < 30 ? note.n : 30, note.c);
		on = t > 5 || (got >= 30 && (down & KEY_A));
		break;
	}
	case 'X':
		if (blink / 12 & 1) center(7, UI_RED, arg, true);
		on = t > 3;
		break;
	case 'S':
		center(11, UI_WHITE, "Y / N", true);
		help = "Y to hear more (A)", small = "B for no";
		if (down & (KEY_A | KEY_Y)) { nsaid = 0; cmd = 'Z'; t = 0; pictureFile = load("romfs:/story/Spoilers01.art"); }
		else on = (down & KEY_B) != 0;
		break;
	case 'Z': { // the spoilers pour past
		int n = pictureFile ? rows_of(pictureFile) : 0, upto = t / 0.016f;
		if (upto > n) upto = n;
		if (pictureFile) picture(pictureFile, upto > 24 ? upto - 24 : 0, upto);
		on = (upto >= n && (down & (KEY_A | KEY_B))) || t > n * 0.016f + 4;
		if (on) free(pictureFile), pictureFile = NULL;
		break;
	}
	case 'V': // a flood of the same box
		for (int i = 0; i < t * 8 && i < 24; i++) {
			int x = (i * 17 + 3) % (46 - (int)strlen(arg)) + 2, y = (i * 5 + 2) % 12 + 1;
			box(x - 1, y - 1, strlen(arg) + 4, 3, UI_RED);
			ui_text(x + 1, y, UI_RED, "%s", arg);
		}
		on = t > 5;
		break;
	case 'G': { // the closing words, | between lines
		int row = 2, col = 0;
		static char out[MAX_TEXT];
		Line l;
		parse(&l, arg);
		memcpy(out, l.c, l.n), out[l.n] = 0;
		for (char *w = out; *w && row < 14;) {
			if (*w == '|') { row++, col = 0, w++; continue; }
			int n = strcspn(w, " |");
			if (col + n > 46) row++, col = 0;
			if (w - out < t * 40) ui_text(2 + col, row, UI_WHITE, "%.*s", n, w);
			col += n + 1;
			w += n + (w[n] == ' ');
		}
		on = (down & KEY_A) && t > 1;
		small = "A to finish";
		break;
	}
	case 'Y': // the error screen, blinking between its two frames
		ui_picture((int)(t * 2) & 1 ? "romfs:/story/guru1.bin" : "romfs:/story/guru0.bin");
		on = t > 4;
		break;
	case 'J': ui_end(); return STORY_WALK;
	case 'E': music_stop(); ui_end(); return STORY_MENU;
	case 'z': // a red punch
		on = t > 0.12f;
		if (!on) ui_fill(0, 0, 400, 240, 0x501010), draw_chat();
		break;
	case 'b': case 'y': break;
	case 0: music_stop(); ui_end(); return STORY_LEVEL;
	case 'B': case 'D': case 'H': break; // drawn above, which also says when they are over
	default: on = true;
	}
	ui_end();
	hint(help, cmd == 'M' || cmd == 'R' ? "any button or the screen" : "", small);
	if (on) next();
	return STORY_ON;
}
