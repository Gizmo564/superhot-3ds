// The two walks through cyberspace (piCyberSpace in the game: 23CBRSPA and 33CBRSPA)
#pragma once
#include <3ds.h>
#include <stdbool.h>

#define WALK_COLS 64 // the game draws its view here as a grid of blocks
#define WALK_ROWS 24
#define WALK_STAGE 30 // romfs/levels/30 and 31 (tools/walk.py)

typedef struct {
	float eye[3], yaw, pitch;
	bool door, back, light; // the cage's door, its back wall, the pillars of light
	bool show;              // false while the screen is black
} WalkView;

// sounds, played by main.c. Channel 0 and 1 are for one-offs, 2 loops
void walk_sound(const char *name, int channel, float volume, float pitch);
void walk_tune(int channel, float volume, float pitch);
void walk_silence(int channel);

void walk_begin(int which);
// dyaw and dpitch: how far the gyro turned you since the last frame; button: how far Y A X B would. True once the walk is over.
bool walk_step(u32 down, u32 held, float button, float dt, float side, float ahead, float dyaw, float dpitch, WalkView *view);
void walk_draw(const u8 grid[WALK_ROWS][WALK_COLS], const u8 red[WALK_ROWS][WALK_COLS]); // both screens
