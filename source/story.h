// The story between levels, played from the scripts tools/story.py makes out of the game's own scenes
#pragma once
#include <3ds.h>
#include <stdbool.h>

enum { STORY_ON, STORY_LEVEL, STORY_MENU };

bool story_open(int before);     // false if no scene comes before this level
bool story_secret(int level);   // the chat a level's terminal opens
int story_step(u32 down, float dt); // also draws both screens
