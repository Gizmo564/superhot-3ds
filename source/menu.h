// The piOS screens: main menu, settings pages and what the lower screen shows while you play
#pragma once
#define VERSION "1.2.0"
#include "world.h"
#define OWN_WEAPON (IT_VASE + 1) // "Start holding": what the level gives you
#include <3ds.h>
#include <stdbool.h>

typedef struct {
	int version;
	// graphics
	int aa, hires, corners, shadows, shine, bounce, muzzle, bloom, glow, haze, vignette, detail, fps;
	// sound
	int volume, slow;
	// controls
	int gyro, turnflip, tiltflip, scheme;
	// testing
	int weapon, foes, layout, endless;
	int lite3d; // added later: older settings files stop before it
	int swap;   // body swap: 0 story levels, 1 everywhere, 2 off
	int waves, challenge; // endless enemies; challenge rule
	// added in 0.12.0
	int look, pad, lefty;               // look speed, Circle Pad dead zone, L and R exchanged
	int cross, scan, grain, tint;       // crosshair style; screen effects
	int mute_words;                     // no sound with the words
	int no_replay;                      // added in 0.13.0
	int chal, mod[MOD_COUNT];           // added in 0.16.0: challenge, and modifiers switched on by hand
	int jump;   // added in 0.17.0: 0 D-pad up, 1 B, 2 bottom screen, 3 auto-hop, 4 L
	int quick, cap30, devkit, nospin; // added in 1.0.0: quick continue, 30 fps cap, DEV page unlocked
	int drawall;                      // added in 1.2.0: draw what walls hide too
} Settings;
extern Settings set;

enum { DO_NOTHING, DO_RESUME, DO_START, DO_RESTART, DO_CALIBRATE, DO_STRESS, DO_MENU, DO_QUIT, DO_NEXT };

extern char level_name[64][24];
#include "save.h"
extern int level_count, menu_level, saved_level; // menu_level: which to start on DO_START
extern bool menu_continue; // DO_START came from superhot.exe, not the level list

typedef struct {
	int held, ammo, target, enemies, ending;
	bool aimed, hit, done, sound, swap;
	int score; // endless: how many are down, -1 otherwise
	float fps, cpu, gpu, age; // age: seconds since the level began
	unsigned tris;
	const char *level;
	float timer; // seconds shown when showtimers.mod is on, otherwise below 0
	bool aim_swap; // someone the swap would take is under the crosshair
} Hud;

unsigned settings_mods(void); // the challenge's modifiers and your own
void settings_load(void);
void settings_save(void);
void main_open(void);
int main_step(u32 down, const touchPosition *touch); // also draws
void pause_open(void);
int pause_step(u32 down, const touchPosition *touch);
void hud_draw(const Hud *h, bool force);
void hud_said(const char *word); // a word the level has shown; NULL clears them
