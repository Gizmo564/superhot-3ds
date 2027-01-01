// The story between levels, played from the scripts tools/story.py makes out of the game's own scenes
#pragma once
#include <3ds.h>
#include <stdbool.h>

enum { STORY_ON, STORY_LEVEL, STORY_MENU, STORY_WALK };

void music_start(const char *name);  // romfs:/snd/name_0.adp and _1.adp, once through (main.c)
void music_stop(void);
bool story_open(int before);     // false if no scene comes before this level
bool story_tunnel(void);         // the short fly-in of a level started from the menu
bool story_out(void);            // the fly-out after a disconnect
bool story_secret(int level);   // the chat a level's terminal opens
int story_walk(void);            // which walk, after STORY_WALK
void story_walked(void);         // carry on with the scene
int story_step(u32 down, float dt); // also draws both screens
