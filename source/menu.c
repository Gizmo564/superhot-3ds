#include "tune.h"
#include "gametext.h"
#include "menu.h"
#include <stddef.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "ui.h"
#include "world.h"

#define CFG_VERSION 2
static const Settings defaults = {CFG_VERSION, 0, 0, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 8, 1, 1, 0, 0, 0, OWN_WEAPON, FOES_LEVEL, 0, 0, 0, 0, 0, 0,
                                  2, 1, 0, 0, 0, 0, 0, 0, 0, 0, {0}};
Settings set;
char level_name[64][24];
int level_count, menu_level, saved_level;
bool menu_continue;
static int slot_pick;
static bool erasing;

static bool read_settings(const char *path) {
	Settings s = defaults;
	FILE *f = fopen(path, "rb");
	bool ok = f && fread(&s, 1, sizeof s, f) >= offsetof(Settings, lite3d) && (s.version == CFG_VERSION || s.version == 1);
	if (f) fclose(f);
	if (!ok) return false;
	set = s;
	if (s.version == 1) set.version = CFG_VERSION, set.weapon = OWN_WEAPON, set.foes = FOES_LEVEL, set.layout = 0; // the old test setup
	return true;
}
void settings_load(void) {
	set = defaults;
	if (!read_settings(CFG)) read_settings(CFG ".bak");
}
void settings_save(void) { write_safely(CFG, &set, sizeof set); }

static const char *const ITEMS[IT_VASE + 2] = {"fists", "pistol", "shotgun", "rifle", "katana", "bat", "bottle", "vase", "level's own"};
// what is in your hand or under the crosshair; ITEMS above is the setting and has no room for all of these
static const char *const NAMES[IT_COUNT] = {"fists", "pistol", "shotgun", "rifle", "katana", "bat", "bottle", "vase", "club", "pipe", "object"};
static const char *const FOES[FOES_COUNT] = {"none", "fists", "pistols", "shotguns", "rifles", "bats", "mixed", "level's own"};
static const char *const ONOFF[] = {"OFF", "ON"};
static const char *const FLIP[] = {"NORMAL", "FLIPPED"};
static const char *const SWAP[] = {"STORY", "ALWAYS", "OFF"};


// the game's challenges (GameData.txt), less the ones that are only a change of looks
#define B(x) (1u << MOD_##x)
static const struct { const char *name; unsigned mods; } CHALLENGES[] = {
	{"none", 0}, {"KATANAONLY", B(KATANA) | B(NOTAKEDOWNS) | B(FASTMOVE)}, {"AD2013", B(KILPUNCH) | B(ONLYGUNS)},
	{"GHOST", B(HOTSWITCH) | B(NOPICKUP) | B(NOSHOOT) | B(KILPUNCH)}, {"FULLSTOP", B(FREELOOK) | B(ONEBULL) | B(FASTBULLETS) | B(TIMEZERO)},
	{"THROWING", B(NOSHOOT) | B(KILTHROW) | B(SOFTPUNCH)}, {"BAREHANDS", B(FREELOOK) | B(NOPICKUP) | B(NOGUNS) | B(NOSHOOT) | B(SHRTSTUN)},
	{"SPEEDRUN", B(TIMERS)}, {"SPEEDRUNrt", B(REALTIMERS) | B(TIMERS)}, {"HOTSWITCH", B(HOTSWITCH) | B(TIMERS)},
	{"HARDMODE", B(FASTTIME) | B(SHRTSTUN) | B(FASTBULLETS) | B(SOFTPUNCH)},
	{"IMPOSSIBLE", B(FASTTIME) | B(ONEBULL) | B(SHRTSTUN) | B(FASTBULLETS) | B(SOFTPUNCH)},
	{"NORESTART", B(NORESTART) | B(TIMEZERO) | B(FREELOOK)}, {"FUNFUNFUN", B(KILTHROW) | B(KILPUNCH)}};
#define CHALS (int)(sizeof CHALLENGES / sizeof *CHALLENGES)
static const char *CHAL_NAMES[CHALS];
// what each modifier is called, and what you type to switch it
static const char *const MODS[MOD_COUNT] = {"hotswitch.mod", "freelook.mod", "timezero.mod", "fasttime.mod", "onebull.mod", "nopickup.mod",
	"noguns.mod", "onlyguns.mod", "kilpunch.mod", "kilthrow.mod", "noshoot.mod", "shrtstun.mod", "longstun.mod", "softpunch.mod",
	"notakedowns.mod", "fastbullets.mod", "fastmove.mod", "katana.mod", "norestarts.mod", "showtimers.mod", "realtimers.mod",
	"godmode.exe", "ammo.exe", "pause.exe", "slowfoes.exe", "fastfoes.exe"};

unsigned settings_mods(void) {
	unsigned m = CHALLENGES[set.chal >= 0 && set.chal < CHALS ? set.chal : 0].mods;
	for (int i = 0; i < MOD_COUNT; i++) m |= (unsigned)(set.mod[i] != 0) << i;
	return m;
}

// type a modifier's name (with or without .mod / .exe) to switch it; "off" clears them all
static char typed[40];
static bool enter_code(void) {
	SwkbdState kb;
	char word[24] = "";
	swkbdInit(&kb, SWKBD_TYPE_QWERTY, 2, sizeof word - 1);
	swkbdSetHintText(&kb, "modifier name, or off");
	if (swkbdInputText(&kb, word, sizeof word) != SWKBD_BUTTON_CONFIRM) return false;
	for (char *c = word; *c; c++) *c = tolower((unsigned char)*c);
	word[strcspn(word, ".")] = 0;
	if (!strcmp(word, "off")) {
		memset(set.mod, 0, sizeof set.mod);
		set.chal = 0;
		strcpy(typed, "all off");
		return true;
	}
	for (int i = 0; i < MOD_COUNT; i++)
		if (strlen(word) == strcspn(MODS[i], ".") && !strncmp(word, MODS[i], strlen(word))) {
			set.mod[i] = !set.mod[i];
			snprintf(typed, sizeof typed, "%s %s", MODS[i], set.mod[i] ? "ON" : "OFF");
			return true;
		}
	strcpy(typed, "unknown command");
	return false;
}

static const char *const SPEED[] = {"50%", "75%", "100%", "125%", "150%", "200%"};
static const char *const DEAD[] = {"small", "normal", "large"};
static const char *const HANDS[] = {"R takes", "L takes"};
static const char *const OFFON[] = {"ON", "OFF"}; // for a setting stored the other way round
static const char *const JUMPS[] = {"D-PAD UP", "B", "TOUCH", "AUTO-HOP", "L (DPAD THROWS)"};
static const char *const CROSS[] = {"CROSS", "DOT", "OFF"};
static const char *const TINT[] = {"none", "warm", "cool", "green", "amber"};

// what each modifier does, in the order of MODS
static const char *const MOD_NOTES[MOD_COUNT] = {
	"Body swap is always allowed", "Looking around does not move time", "Standing still stops time fully", "Time creeps faster when still",
	"Guns hold a single bullet", "You cannot pick anything up", "You cannot pick up guns", "You can only pick up guns",
	"One punch kills", "Anything you throw kills", "Guns only work thrown", "Stuns last half as long",
	"Stuns last twice as long", "Takes five punches, not three", "No punching or grabbing enemies", "Enemy bullets fly faster",
	"You walk a little faster", "Katana only", "Dying sends you to the menu", "Show a level timer",
	"Timer counts real time", "Nothing can kill you", "Your ammo never runs down", "Time is held near a standstill",
	"Enemies at half speed", "Enemies at one and a half speed"};
// ---- settings pages ----
typedef struct { const char *label; int *value; int count; const char *const *names; int action; const char *note; } Row;
#define ONOFF_ROW(label, field, note) {label, &set.field, 2, ONOFF, 0, note}
#define RUN(label, action, note) {label, NULL, 0, NULL, action, note}
enum { SHOW_README = 100, SHOW_CREDITS, TYPE_CODE, NEEDS_RESTART = 200 };
#define MOD_ROW(m) {NULL, &set.mod[m], 2, ONOFF, NEEDS_RESTART, NULL} // labelled from MODS

static const Row input_rows[] = {
	RUN("Resume", DO_RESUME, "Back to the level"),
	ONOFF_ROW("Gyro look", gyro, "Move the 3DS to look around"),
	RUN("Recalibrate gyro", DO_CALIBRATE, "Set it down flat and still first"),
	{"Gyro turning", &set.turnflip, 2, FLIP, 0, "Flip left and right"},
	{"Gyro tilt", &set.tiltflip, 2, FLIP, 0, "Flip up and down"},
	{"Look speed", &set.look, 6, SPEED, 0, "Gyro and Y A X B"},
	{"Circle Pad dead zone", &set.pad, 3, DEAD, 0, "How far to push before moving"},
	{"Trigger", &set.lefty, 2, HANDS, 0, "The other trigger throws"},
	{"Jump", &set.jump, 5, JUMPS, 0, "L jumps: any D-pad press throws"},
	RUN("Restart level", DO_RESTART, "Start this level over"),
	RUN("Quit to piOS", DO_MENU, "Leave the level for the menu"),
};
static const char *const UNMUTE[] = {"ON", "OFF"};
static const Row play_rows[] = {
	ONOFF_ROW("Quick continue", quick, "superhot.exe skips to the level"),
	{"Replay after a level", &set.no_replay, 2, UNMUTE, 0, "Your run at full speed"},
	{"Endless enemies", &set.waves, 2, ONOFF, NEEDS_RESTART, "The level's enemies keep coming"},
	{"Challenge", &set.chal, CHALS, CHAL_NAMES, NEEDS_RESTART, "Sets its own modifiers"},
	MOD_ROW(MOD_HOTSWITCH), MOD_ROW(MOD_FREELOOK), MOD_ROW(MOD_TIMEZERO), MOD_ROW(MOD_FASTTIME), MOD_ROW(MOD_ONEBULL),
	MOD_ROW(MOD_NOPICKUP), MOD_ROW(MOD_NOGUNS), MOD_ROW(MOD_ONLYGUNS), MOD_ROW(MOD_KILPUNCH), MOD_ROW(MOD_KILTHROW),
	MOD_ROW(MOD_NOSHOOT), MOD_ROW(MOD_SHRTSTUN), MOD_ROW(MOD_LONGSTUN), MOD_ROW(MOD_SOFTPUNCH), MOD_ROW(MOD_NOTAKEDOWNS),
	MOD_ROW(MOD_FASTBULLETS), MOD_ROW(MOD_FASTMOVE), MOD_ROW(MOD_KATANA), MOD_ROW(MOD_NORESTART), MOD_ROW(MOD_TIMERS),
	MOD_ROW(MOD_REALTIMERS),
#ifndef FAITHFUL // the Faithful build keeps the story's rule
	{"Body swap", &set.swap, 3, SWAP, 0, "L+R on the enemy you aim at"},
#endif
	RUN("Restart level", DO_RESTART, "Start this level over"),
};
static const Row gfx_rows[] = {
	ONOFF_ROW("Battery saver", cap30, "Half the frame rate, 30 at most"),
	{"Spinning objects", &set.nospin, 2, OFFON, 0, "Fans and turntables turn"},
	{"Skip hidden walls", &set.drawall, 2, OFFON, 0, "Faster: leaves out unseen parts"},
	ONOFF_ROW("Lighter 3D", lite3d, "In 3D, skip corners, bloom, AA"),
	ONOFF_ROW("Anti-aliasing", aa, "Heavy: smoother edges"),
	ONOFF_ROW("Sharp 2D (800 wide)", hires, "Only with 3D off, not with AA"),
	ONOFF_ROW("Corner shading", corners, "Heavy: 4x the level triangles"),
	ONOFF_ROW("Enemy shadows", shadows, "Soft shadow under each enemy"),
	ONOFF_ROW("Glass shine", shine, "Glints on the crystal enemies"),
	ONOFF_ROW("Bouncing shards", bounce, "Broken pieces bounce on landing"),
	ONOFF_ROW("Muzzle flash", muzzle, "Flash when a gun fires"),
	ONOFF_ROW("Bloom", bloom, "Soft glow around lights"),
	ONOFF_ROW("Glowing insides", glow, "Broken pieces glow inside"),
	ONOFF_ROW("Distance haze", haze, "Fades far things"),
	ONOFF_ROW("Vignette", vignette, "Darker screen edges"),
	{"Crosshair", &set.cross, 3, CROSS, 0, "Cross, dot or none"},
	ONOFF_ROW("Scanlines", scan, "Old monitor lines"),
	ONOFF_ROW("Film grain", grain, "Faint moving noise"),
	{"Colour tint", &set.tint, 5, TINT, 0, "Tint the whole picture"},
	ONOFF_ROW("Full-detail enemies", detail, "Heavy: no far-away models"),
	ONOFF_ROW("Show frame rate", fps, "Frames per second on screen"),
};
static const char *const VOL[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10"};
static const Row audio_rows[] = {
	{"Volume", &set.volume, 11, VOL, 0, "Overall loudness"},
	ONOFF_ROW("Slow with time", slow, "Sounds slow down with time"),
	{"Word sounds", &set.mute_words, 2, UNMUTE, 0, "The spoken SUPER and HOT"},
};
static const Row test_rows[] = {
	{"Enter a command", NULL, 0, NULL, TYPE_CODE, typed},
	MOD_ROW(CHEAT_GOD), MOD_ROW(CHEAT_AMMO), MOD_ROW(CHEAT_PAUSE), MOD_ROW(CHEAT_SLOWFOES), MOD_ROW(CHEAT_FASTFOES),
	{"Start holding", &set.weapon, IT_VASE + 2, ITEMS, NEEDS_RESTART, "Begin the level with this item"},
	{"Enemies", &set.foes, FOES_COUNT, FOES, NEEDS_RESTART, "How the enemies behave"},
	{"Weapons laid out", &set.layout, 2, ONOFF, NEEDS_RESTART, "One of each, in front of you"},
	{"Endless ammo", &set.endless, 2, ONOFF, 0, "Guns never empty"},
	RUN("Restart level", DO_RESTART, "Start this level over"),
	RUN("Skip to next level", DO_NEXT, "Jump ahead one level"),
	RUN("Stress test (40s)", DO_STRESS, "Measures frame rate, saves report"),
};
static const Row file_rows[] = {RUN("readme.txt", SHOW_README, "About the game"), RUN("credits.exe", SHOW_CREDITS, "Who made it")};
#define N(a) (int)(sizeof a / sizeof *a)
static const struct { const char *name; const Row *row; int n; } pages[] = {
	{"INPUT", input_rows, N(input_rows)}, {"PLAY", play_rows, N(play_rows)}, {"GFX", gfx_rows, N(gfx_rows)}, {"AUDIO", audio_rows, N(audio_rows)},
	{"DEV", test_rows, N(test_rows)}, {"FILES", file_rows, N(file_rows)}};
#define PAGES N(pages)
#define DEV_PAGE 4
static bool hidden(int page) { return page == DEV_PAGE && !set.devkit; }
#define SHOWN 8 // rows of a page visible at once, from console row 3

static int page, sel, top_row, view; // view: 0 the pages, else a file being read
static bool dirty, restart_due;

static void draw_readme(void) {
	ui_frame("readme.txt");
	ui_team(22);
	ui_center(7, UI_GREY, GT_0);
	ui_center(9, UI_WHITE, GT_1);
	ui_center(10, UI_GREY, "Released on 25th of February 2016");
}
static void draw_credits(void) {
	ui_frame("credits.exe");
	ui_center(4, UI_WHITE, "SUPERHOT");
	ui_center(5, UI_GREY, "by SUPERHOT Team");
	ui_center(8, UI_GREY, "3DS port for personal use");
	ui_center(9, UI_GREY, "gizmo564");
	ui_center(11, UI_GREY, "version " VERSION);
}

static void draw_pause(void) {
	ui_begin(GFX_BOTTOM);
	if (view) {
		if (view == SHOW_README) draw_readme(); else draw_credits();
		ui_text(2, 13, UI_GREY, "B back");
		ui_end();
		return;
	}
	ui_frame("SETTINGS");
	for (int i = 0, c = 1; i < PAGES; c += strlen(pages[i].name) + 2, i++) {
		if (hidden(i)) { c -= strlen(pages[i].name) + 2; continue; }
		char tab[12];
		snprintf(tab, sizeof tab, " %s ", pages[i].name);
		if (i == page) ui_mark(c, 1, tab); else ui_text(c, 1, UI_GREY, "%s", tab);
	}
	ui_rule(2);
	const Row *r = pages[page].row;
	for (int i = top_row; i < pages[page].n && i < top_row + SHOWN; i++) {
		const char *value = r[i].value ? r[i].names[*r[i].value] : "";
		const char *label = r[i].label ? r[i].label : MODS[r[i].value - set.mod];
		char line[40];
		int dots = 34 - (int)strlen(value);
		snprintf(line, sizeof line, " %s ", label);
		for (int k = strlen(line); r[i].value && k < dots && k < 38; k++) line[k] = '.', line[k + 1] = 0;
		snprintf(line + strlen(line), sizeof line - strlen(line), " %s ", value);
		if (i == sel) ui_mark(1, 3 + i - top_row, line); else ui_text(1, 3 + i - top_row, UI_WHITE, "%s", line);
	}
	if (top_row > 0) ui_text(38, 3, UI_GREY, "^");
	if (top_row + SHOWN < pages[page].n) ui_text(38, 2 + SHOWN, UI_GREY, "v");
	ui_rule(11);
	const char *note = r[sel].label ? r[sel].note : MOD_NOTES[r[sel].value - set.mod];
	if (r[sel].action == TYPE_CODE && !typed[0]) note = "Type a modifier name, or off";
	if (note) ui_text(2, 12, UI_GREY, "%s", note);
	ui_text(2, 13, UI_GREY, "L/R page  A change  START back");
	ui_end();
}

void pause_open(void) { for (int i = 0; i < CHALS; i++) CHAL_NAMES[i] = CHALLENGES[i].name; page = sel = top_row = view = 0; restart_due = false; dirty = true; }

static int leave(void) {
	settings_save();
	return restart_due ? DO_RESTART : DO_RESUME;
}

int pause_step(u32 down, const touchPosition *touch) {
	int done = DO_NOTHING, turn = 0;
	bool choose = false;
	if (view) {
		if (down & (KEY_B | KEY_A | KEY_START | KEY_TOUCH)) view = 0, dirty = true;
	} else {
		if (down & (KEY_START | KEY_B)) return leave();
		if (down & KEY_L) turn = PAGES - 1;
		if (down & KEY_R) turn = 1;
		if ((down & KEY_TOUCH) && touch->py < 32) {
			for (int i = 0, c = 1; i < PAGES; c += strlen(pages[i].name) + 2, i++)
				if (hidden(i)) c -= strlen(pages[i].name) + 2;
				else if (touch->px >= c * 8 && touch->px < (c + (int)strlen(pages[i].name) + 2) * 8) turn = (i - page + PAGES) % PAGES;
		}
		if (turn && hidden((page + turn) % PAGES)) turn = turn == 1 ? 2 : PAGES - 2; // step over it
		if (turn) page = (page + turn) % PAGES, sel = top_row = 0, dirty = true;
		int n = pages[page].n;
		if (down & (KEY_DUP | KEY_CPAD_UP)) sel = (sel + n - 1) % n, dirty = true;
		if (down & (KEY_DDOWN | KEY_CPAD_DOWN)) sel = (sel + 1) % n, dirty = true;
		if ((down & KEY_TOUCH) && touch->py >= 48 && touch->py < 48 + SHOWN * 16) {
			int i = top_row + (touch->py - 48) / 16;
			// a first tap only selects a setting, so a stray touch cannot change it
			if (i < n) choose = i == sel || !pages[page].row[i].value, sel = i, dirty = true;
		}
		if (sel < top_row) top_row = sel;
		if (sel >= top_row + SHOWN) top_row = sel - SHOWN + 1;
		int step = down & KEY_DLEFT ? -1 : down & KEY_DRIGHT ? 1 : 0; // not the Circle Pad: too easy to nudge
		const Row *r = &pages[page].row[sel];
		if (choose || (down & KEY_A)) step = 1, choose = true;
		if (step && r->value) {
			*r->value = (*r->value + r->count + step) % r->count;
			if (r->action == NEEDS_RESTART) restart_due = true;
			dirty = true;
		} else if (choose && r->action) {
			if (r->action == SHOW_README || r->action == SHOW_CREDITS) view = r->action, dirty = true;
			else if (r->action == TYPE_CODE) { if (enter_code()) restart_due = true, settings_save(); dirty = true; }
			else {
				settings_save();
				done = r->action == DO_RESUME ? leave() : r->action;
			}
		}
	}
	if (dirty) draw_pause(), dirty = false;
	return done;
}

// ---- the main menu ----
static const struct { const char *name, *type; } files[] = {
	{"superhot.exe", "--FILE->"}, {"LEVELS", ">FOLDER<"}, {"SAVES", ">FOLDER<"}, {"SETTINGS", ">FOLDER<"}, {"readme.txt", "--FILE->"},
	{"credits.exe", "--FILE->"}, {"quit.exe", "--FILE->"}, {"rocket.exe", "--FILE->"}};
enum { F_PLAY, F_LEVELS, F_SAVES, F_SETTINGS, F_README, F_CREDITS, F_QUIT, F_ROCKET };
static const char *const FILE_NOTES[] = {"Start or continue the story", "Play any level you have opened",
	"Your save files", "Controls, play, graphics, sound", "About the game", "Who made it", "Close the game"};
static int pick, open_file, code, frame, level_pick;
static bool rocket, in_settings, menu_dirty;

// the hidden file: type it out a letter at a time
static void draw_rocket(void) {
	static const char *const art[] = {"    /\\    ", "   /  \\   ", "   |  |   ", "   |  |   ", "  /|  |\\  ", " /_|__|_\\ ", "    /\\    ", "   *  *   "};
	ui_begin(GFX_BOTTOM);
	ui_frame("rocket.exe");
	for (int i = 0; i < 8; i++) ui_text(15, 2 + i, i < 6 ? UI_WHITE : (frame / 8 + i) & 1 ? UI_WHITE : UI_GREY, "%s", art[i]);
	const char *words = "ported by team rocket";
	int n = frame / 5 < (int)strlen(words) ? frame / 5 : (int)strlen(words);
	ui_text(9, 11, UI_WHITE, "%.*s%s", n, words, frame / 20 & 1 ? "_" : "");
	ui_end();
}

static void draw_main(void) {
	ui_begin(GFX_TOP);
	ui_frame(NULL);
	for (int i = 0; i < (rocket ? 8 : 7); i++) {
		char line[32];
		snprintf(line, sizeof line, " %-12s %s ", files[i].name, files[i].type);
		if (i == pick) ui_mark(1, 2 + i, line); else ui_text(1, 2 + i, UI_WHITE, "%s", line);
	}
	ui_rule(12);
	ui_text(2, 13, UI_WHITE, "C:\\");
	ui_text(27, 2, UI_WHITE, "%s", files[pick].name);
	if (pick == F_PLAY) ui_text(27, 4, UI_GREY, GT_2);
	ui_end();
	if (open_file == F_ROCKET + 1) { draw_rocket(); return; }
	ui_begin(GFX_BOTTOM);
	if (open_file == F_CREDITS + 1) draw_credits();
	else if (open_file == F_LEVELS + 1) {
		ui_frame("LEVELS");
		int top = level_pick - 4 < 0 ? 0 : level_pick - 4;
		if (top > level_count - 9) top = level_count > 9 ? level_count - 9 : 0;
		for (int i = top; i < level_count && i < top + 9; i++) {
			char line[40], best[12] = "";
			float t = save_best_time(i);
			if (t > 0) snprintf(best, sizeof best, "%d:%04.1f", (int)t / 60, fmodf(t, 60));
			snprintf(line, sizeof line, " %02d %-16s %c %6s", i + 1, level_name[i], save_has_cleared(slot_now, i) ? '*' : ' ', best);
			if (i == level_pick) ui_mark(2, 2 + i - top, line); else ui_text(2, 2 + i - top, UI_WHITE, "%s", line);
		}
	} else if (open_file == F_SAVES + 1) {
		ui_frame("SAVES");
		for (int i = 0; i < SLOTS; i++) {
			char line[40];
			snprintf(line, sizeof line, " %c slot%d.sav  %s", i == slot_now ? '*' : ' ', i + 1, slots[i].used ? "" : "empty");
			if (i == slot_pick) ui_mark(2, 2 + i * 3, line); else ui_text(2, 2 + i * 3, UI_WHITE, "%s", line);
			if (slots[i].used)
				ui_text(5, 3 + i * 3, UI_GREY, "level %02d  %d done  %d secrets  endless %d", (int)slots[i].level + 1, save_cleared_count(i), save_secret_count(i), (int)slots[i].best);
		}
		if (erasing) ui_text(2, 11, UI_WHITE, "X again erases slot%d.sav", slot_pick + 1);
	} else draw_readme();
	if (!open_file && pick < F_ROCKET) ui_text(2, 12, UI_GREY, "%s", FILE_NOTES[pick]);
	ui_text(2, 13, UI_GREY, open_file == F_LEVELS + 1 ? "A play  B back  L/R jump" : open_file == F_SAVES + 1 ? "A use  X erase  B back" : open_file ? "B back" : "A open");
	ui_end();
}

void main_open(void) { pick = open_file = code = 0; in_settings = false; menu_dirty = true; }

int main_step(u32 down, const touchPosition *touch) {
	static const u32 secret[10] = {KEY_DUP, KEY_DUP, KEY_DDOWN, KEY_DDOWN, KEY_DLEFT, KEY_DRIGHT, KEY_DLEFT, KEY_DRIGHT, KEY_B, KEY_A};
	int done = DO_NOTHING, n = rocket ? 8 : 7;
	frame++;
	if (in_settings) {
		int r = pause_step(down, touch);
		if (r == DO_RESUME || r == DO_RESTART || r == DO_MENU || r == DO_NEXT) in_settings = false, menu_dirty = true;
		else if (r == DO_CALIBRATE || r == DO_STRESS) return r;
		if (in_settings) return DO_NOTHING;
		down = 0;
	}
	u32 keys = down & (KEY_DUP | KEY_DDOWN | KEY_DLEFT | KEY_DRIGHT | KEY_A | KEY_B);
	if (keys && !open_file) {
		code = keys & secret[code] ? code + 1 : (keys & KEY_DUP ? 1 : 0);
		if (code == 10) { rocket = true; set.devkit = 1; settings_save(); code = 0; pick = F_ROCKET; menu_dirty = true; return DO_NOTHING; }
	}
	if (open_file) {
		int step = 0;
		if (open_file == F_LEVELS + 1) {
			if (down & (KEY_DUP | KEY_CPAD_UP)) step = -1;
			if (down & (KEY_DDOWN | KEY_CPAD_DOWN)) step = 1;
			if (down & (KEY_L | KEY_DLEFT)) step = -8;
			if (down & (KEY_R | KEY_DRIGHT)) step = 8;
		}
		if (open_file == F_SAVES + 1) {
			int move = down & (KEY_DUP | KEY_CPAD_UP) ? SLOTS - 1 : down & (KEY_DDOWN | KEY_CPAD_DOWN) ? 1 : 0;
			if (move) slot_pick = (slot_pick + move) % SLOTS, erasing = false, menu_dirty = true;
			else if (down & KEY_X) {
				if (erasing) save_erase(slot_pick), erasing = false;
				else erasing = slots[slot_pick].used;
				menu_dirty = true;
			} else if (down & KEY_A) save_pick(slot_pick), erasing = false, menu_dirty = true;
			else if (down & (KEY_B | KEY_START)) open_file = 0, erasing = false, menu_dirty = true;
			saved_level = slots[slot_now].level;
		}
		else if (step) level_pick = (level_pick + step + level_count) % level_count, menu_dirty = true;
		else if (open_file == F_LEVELS + 1 && (down & KEY_A)) done = DO_START, menu_level = level_pick, menu_continue = false;
		else if (down & (KEY_B | KEY_A | KEY_START)) open_file = 0, menu_dirty = true;
	} else {
		if (down & (KEY_DUP | KEY_CPAD_UP)) pick = (pick + n - 1) % n, menu_dirty = true;
		if (down & (KEY_DDOWN | KEY_CPAD_DOWN)) pick = (pick + 1) % n, menu_dirty = true;
		if (down & (KEY_A | KEY_START)) {
			menu_dirty = true;
			if (pick == F_PLAY) done = DO_START, menu_level = saved_level, menu_continue = true;
			else if (pick == F_QUIT) done = DO_QUIT;
			else if (pick == F_SETTINGS) { in_settings = true; pause_open(); page = 1; pause_step(0, touch); return DO_NOTHING; }
			else open_file = pick + 1, frame = 0, level_pick = saved_level, slot_pick = slot_now;
		}
	}
	// drawn twice over, so both of the top screen's buffers hold it
	static int again;
	if (menu_dirty) again = 2, menu_dirty = false;
	if (again) draw_main(), again--;
	else if (open_file == F_ROCKET + 1) draw_rocket();
	return done;
}

// ---- while playing ----

static char heard[4][48];
static int nheard, said_count;
void hud_said(const char *word) {
	said_count++;
	if (!word) { nheard = 0; return; }
	if (nheard == 4) memmove(heard, heard + 1, sizeof heard - sizeof *heard), nheard--;
	snprintf(heard[nheard++], sizeof *heard, "%s", word);
}

void hud_draw(const Hud *h, bool force) {
	static char last[200];
	char now[200];
	snprintf(now, sizeof now, "%.1f %d %d %d %d %d %d%d%d %d %d %.0f %.1f %.1f", h->timer, h->held, h->ammo, h->target, h->enemies, h->ending, h->aimed, h->hit, h->done,
	         said_count, h->swap * 1000 + h->score, set.fps ? h->fps : 0, set.fps ? h->cpu : 0, set.fps ? h->gpu : 0);
	if (h->aim_swap) strcat(now, " A");
	if (!force && !strcmp(now, last)) return;
	strcpy(last, now);
	ui_begin(GFX_BOTTOM);
	if (h->ending) ui_word(h->ending);
	else {
		ui_frame("superhot.exe");
		for (int i = 0; i < nheard; i++) ui_text(2, 2 + i, i == nheard - 1 ? UI_WHITE : UI_GREY, "> %.34s", heard[i]);
		if (!nheard) ui_text(2, 2, UI_GREY, "> %s", h->level);
		ui_rule(6);
		ui_text(2, 7, UI_WHITE, "holding  %s", NAMES[h->held]);
		if (h->held == IT_PISTOL || h->held == IT_SHOTGUN || h->held == IT_RIFLE)
			ui_text(2, 8, UI_WHITE, "ammo     %d%s", h->ammo > 0 ? h->ammo : 0, h->ammo > 0 ? "" : "  - throw it");
		if (h->score >= 0) ui_text(2, 9, UI_GREY, "down     %d", h->score);
		else ui_text(2, 9, UI_GREY, "enemies  %d", h->enemies);
		if (h->target >= 0) {
			char take[40];
			snprintf(take, sizeof take, " %c  take %s ", set.lefty ? 'L' : 'R', NAMES[h->target]);
			if (h->aimed || h->held == IT_FIST) ui_mark(2, 10, take);
		}
		if (h->aim_swap) ui_mark(2, 11, " press L + R together: SWAP BODIES ");
		else if (h->swap) ui_text(2, 11, UI_WHITE, "aim at someone: L + R swaps bodies");
		if (h->timer >= 0) ui_text(24, 7, UI_WHITE, "time %7.2f", h->timer);
		if (h->hit) ui_mark(2, 11, " YOU WERE HIT - R to restart ");
		else if (h->done && !h->swap) ui_text(2, 11, UI_WHITE, "all down - take the pyramid");
		if (set.fps) ui_text(2, 12, UI_GREY, "%3.0f fps  cpu %4.1f gpu %4.1f ms", h->fps, h->cpu, h->gpu);
		if (!h->sound) ui_text(2, 12, UI_GREY, "no sound (no DSP firmware)");
		ui_text(2, 13, UI_GREY, "C:\\LEVELS\\%s", h->level);
		ui_text(27, 13, UI_GREY, "START menu");
	}
	ui_end();
}
