// How each sound is played: which recording, how loud, which ear, how fast. No 3DS calls.
// The numbers follow the game's sound prefabs and its AudioManager.
#pragma once
#include "world.h"

#define CLIPS 25
#define CLIP_RATE 32000
extern const char *const clip_name[CLIPS]; // files in romfs:/snd

int sound_clip(int kind);     // one of that sound's recordings, picked at random
float sound_pitch(int kind);  // the random pitch it starts with
bool sound_slows(int kind);   // whether it drags when time does
// left and right loudness for a sound at pos, heard at ear with the unit vector right pointing to your right
void sound_mix(int kind, const float pos[3], const float ear[3], const float right[3], float *l, float *r);
// playback speed from game time, easing between calls; *scale starts at 0
float sound_time(float *scale, float time_scale, float dt);
