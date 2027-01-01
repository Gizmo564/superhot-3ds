// The piOS screens: main menu, settings pages and what the lower screen shows while you play
#pragma once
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
	int lite3d; // added later: must stay last, older settings files stop before it
} Settings;
extern Settings set;

enum { DO_NOTHING, DO_RESUME, DO_START, DO_RESTART, DO_CALIBRATE, DO_STRESS, DO_MENU, DO_QUIT, DO_NEXT };

extern char level_name[64][24];
extern int level_count, menu_level, saved_level; // menu_level: which to start on DO_START

typedef struct {
	int held, ammo, target, enemies, ending;
	bool aimed, hit, done, sound;
	float fps, cpu, gpu, age; // age: seconds since the level began
	unsigned tris;
	const char *level;
} Hud;

void settings_load(void);
void settings_save(void);
void main_open(void);
int main_step(u32 down, const touchPosition *touch); // also draws
void pause_open(void);
int pause_step(u32 down, const touchPosition *touch);
void hud_draw(const Hud *h, bool force);
void hud_said(const char *word); // a word the level has shown; NULL clears them
