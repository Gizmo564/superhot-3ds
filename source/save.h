// Three save files, kept together on the card. No 3DS calls.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SLOTS 3
typedef struct {
	int32_t used, level, best; // level: where superhot.exe carries on; best: most down in endless
	uint32_t cleared[2];       // one bit for each level finished
} SaveSlot;
extern SaveSlot slots[SLOTS];
extern int slot_now;

void saves_load(const char *path, int level_count); // also takes over the single save of older versions
void saves_write(void);
// writes beside the file and swaps it in, keeping the last good one as path.bak
bool write_safely(const char *path, const void *data, size_t n);
void save_time(int level, float seconds); // kept if it is this slot's fastest
float save_best_time(int level);          // 0: none yet
void saves_move(const char *path); // keep what is loaded, in another file
void save_level(int level);     // you are now on this level
void save_cleared(int level);
bool save_has_cleared(int slot, int level);
int save_cleared_count(int slot);
void save_secret(int level);    // its terminal has been opened
int save_secret_count(int slot);
void save_kills(int kills);     // kept if it is the best; written with the next save
void save_pick(int slot);
void save_erase(int slot);
