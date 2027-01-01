// the game's walkable floor: romfs/levels/NN/nav.bin, made by tools/nav.py
#pragma once
#include <stdbool.h>
#include <stdio.h>

void nav_load(FILE *f);                                     // NULL forgets the last level's
bool nav_near(const float p[3]);                             // on or close over the floor (true without one)
bool nav_snap(float p[3]);                                  // moves p onto the floor if it is off it (and near it)
void nav_toward(const float to[3]);                         // where everybody is heading
bool nav_next(const float from[3], float *gx, float *gz);   // the point to walk at; false: walk straight there
