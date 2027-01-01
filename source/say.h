// the words a level flashes up, and when: romfs/levels/NN/say.txt, made by tools/say.py
#pragma once
#include <stdbool.h>

void say_load(const char *path);                       // starts from the top
const char *say_step(float rdt, float dt, int standing); // the word to show now, or NULL; sets say_new
// the tutorial and the hacker's room (tools/flows.py) also look at the player
void say_player(const float feet[3], bool pushing); // call before say_step
extern bool say_block, say_camera, say_glitch, say_end; // hold still; look through the camera; one glitch; level over
void say_camera_done(void);
const char *say_music(void); // a track to start ("stop" ends it), once
extern float say_size;                                 // 1, or less for a word the game shows small
extern bool say_new;                                   // true on the step a word first shows
