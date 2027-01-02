#include "ui.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "font.h"

// Drawn here first and copied over whole: the bottom screen has one buffer, and clearing and redrawing it in
// place showed as a glitch.
static u8 fb[400 * 240 * 3], *screenBuffer;
static int width;
static gfxScreen_t shown;

void ui_begin(gfxScreen_t screen) {
	shown = screen;
	screenBuffer = gfxGetFramebuffer(screen, GFX_LEFT, NULL, NULL);
	width = screen == GFX_TOP ? 400 : 320;
	memset(fb, 0, width * 240 * 3);
}
bool ui_picture(const char *path) {
	FILE *f = fopen(path, "rb");
	if (!f) return false;
	bool ok = fread(fb, 1, 400 * 240 * 3, f) == 400 * 240 * 3;
	fclose(f);
	return ok;
}
void ui_end(void) {
	memcpy(screenBuffer, fb, width * 240 * 3);
	GSPGPU_FlushDataCache(screenBuffer, width * 240 * 3);
}
int ui_cols(void) { return width / 8; }

// the screens are stored on their side: columns of 240, bottom pixel first
void ui_fill(int x, int y, int w, int h, u32 color) {
	for (int i = x < 0 ? 0 : x; i < x + w && i < width; i++)
		for (int j = y < 0 ? 0 : y; j < y + h && j < 240; j++) {
			u8 *p = fb + (i * 240 + 239 - j) * 3;
			p[0] = color; p[1] = color >> 8; p[2] = color >> 16;
		}
}

// a 5 x 8 cut of the font, for the pictures made of letters
void ui_small(int x, int y, char c, u32 color) {
	if (c < 33 || c > 126) return;
	for (int j = 0; j < 8; j++)
		for (int i = 0; i < 5; i++) { // columns picked, not merged, so M N K X stay themselves
			static const int from[5] = {0, 1, 3, 5, 6};
			if ((FONT[c - 32][j * 2] | FONT[c - 32][j * 2 + 1]) & (128 >> from[i])) ui_fill(x + i, y + j, 1, 1, color);
		}
}

void ui_cells(const u8 *grid, const u8 *red) {
	for (int x = 0; x < 400; x++) {
		int i = x * 64 / 400;
		u8 *p = fb + x * 240 * 3; // a column, bottom pixel first
		for (int j = 239; j >= 0; j--, p += 3) {
			int y = j, cell = y / 10 * 64 + i; // y down from the top of the screen
			int v = grid[cell];
			if ((x & 1) && (y & 1)) v = v * 5 / 8; // the game draws them with its shaded block letter
			p[0] = p[1] = red[cell] ? v / 4 : v;
			p[2] = v;
		}
	}
}

void ui_big(int x, int y, char c, int scale, u32 color) {
	if (c < 33 || c > 126) return;
	for (int j = 0; j < 16; j++)
		for (int i = 0; i < 8; i++)
			if (FONT[c - 32][j] & (128 >> i)) ui_fill(x + i * scale, y + j * scale, scale, scale, color);
}

static void glyph(int col, int row, char c, u32 color) {
	if (c < 33 || c > 126) return;
	for (int y = 0; y < 16; y++)
		for (int x = 0; x < 8; x++)
			if (FONT[c - 32][y] & (128 >> x)) ui_fill(col * 8 + x, row * 16 + y, 1, 1, color);
}

void ui_text(int col, int row, u32 color, const char *fmt, ...) {
	char text[80];
	va_list a;
	va_start(a, fmt);
	vsnprintf(text, sizeof text, fmt, a);
	va_end(a);
	for (int i = 0; text[i]; i++) glyph(col + i, row, text[i], color);
}

void ui_mark(int col, int row, const char *text) {
	ui_fill(col * 8, row * 16, strlen(text) * 8, 16, UI_WHITE);
	ui_text(col, row, UI_BLACK, "%s", text);
}

void ui_center(int row, u32 color, const char *text) { ui_text((ui_cols() - (int)strlen(text)) / 2, row, color, "%s", text); }

void ui_rule(int row) { ui_fill(3, row * 16 + 8, width - 7, 1, UI_GREY); }

void ui_frame(const char *title) {
	ui_rule(0);
	ui_rule(14);
	ui_fill(3, 8, 1, 14 * 16, UI_GREY);
	ui_fill(width - 5, 8, 1, 14 * 16, UI_GREY);
	const char *os = "0mni-piOS-v2.1.01p";
	int at = ui_cols() - (int)strlen(os) - 2;
	ui_fill(at * 8, 14 * 16, strlen(os) * 8, 16, UI_BLACK);
	ui_text(at, 14, UI_WHITE, "%s", os);
	if (title) {
		ui_fill(16, 0, (strlen(title) + 2) * 8, 16, UI_BLACK);
		ui_text(3, 0, UI_WHITE, "%s", title);
	}
}

static void blocks(int from, int to, int x, int y, int w, int h, int gap) {
	for (int j = 0; j < ART_ROWS; j++)
		for (int i = from; i < to; i++)
			if (ART[j][i] == '#') ui_fill(x + (i - from) * w, y + j * h, w, h - gap, UI_WHITE);
}

void ui_word(int which) {
	int from = which == 1 ? ART_LEFT : ART_SPLIT, to = which == 1 ? ART_SPLIT - 1 : ART_RIGHT;
	blocks(from, to, (width - (to - from) * 6) / 2, (240 - ART_ROWS * 18) / 2, 6, 18, 2);
}

void ui_team(int top) {
	static const char *const team[ART_ROWS] = {
		"########  ########   #####   ##     ##",
		"   ##     ##        ##   ##  ###   ###",
		"   ##     ##       ##     ## #### ####",
		"   ##     ######   ######### ## ### ##",
		"   ##     ##       ##     ## ##  #  ##",
		"   ##     ##       ##     ## ##     ##",
		"   ##     ######## ##     ## ##     ##"};
	for (int j = 0; j < ART_ROWS; j++)
		for (int i = 0; team[j][i]; i++)
			if (team[j][i] == '#') ui_fill((width - 38 * 4) / 2 + i * 4, top + j * 5, 4, 5, UI_WHITE);
	int n = ART_RIGHT - ART_LEFT;
	blocks(ART_LEFT, ART_RIGHT, (width - n * 4) / 2, top + 44, 4, 5, 0);
}
