#include "save.h"
#include <stdio.h>
#include <string.h>

#define MAGIC 0x53334853u // "SH3S"
typedef struct { uint32_t magic, now; SaveSlot slot[SLOTS]; } File;

SaveSlot slots[SLOTS];
int slot_now;
static char where[256];

void saves_load(const char *path, int level_count) {
	snprintf(where, sizeof where, "%s", path);
	memset(slots, 0, sizeof slots);
	slot_now = 0;
	File file;
	FILE *f = fopen(where, "rb");
	if (!f) return;
	size_t n = fread(&file, 1, sizeof file, f);
	fclose(f);
	if (n == sizeof file && file.magic == MAGIC) {
		memcpy(slots, file.slot, sizeof slots);
		slot_now = file.now < SLOTS ? file.now : 0;
	} else if (n == 4) { // before 0.13.0 the file was just the level number
		int32_t level;
		memcpy(&level, &file, 4);
		slots[0].used = 1;
		slots[0].level = level;
	}
	for (int i = 0; i < SLOTS; i++)
		if (slots[i].level < 0 || slots[i].level >= level_count) slots[i].level = 0;
}

void saves_move(const char *path) { snprintf(where, sizeof where, "%s", path); saves_write(); }
void saves_write(void) {
	File file = {MAGIC, slot_now, {slots[0], slots[1], slots[2]}};
	FILE *f = fopen(where, "wb");
	if (f) fwrite(&file, sizeof file, 1, f), fclose(f);
}

void save_level(int level) { slots[slot_now].used = 1; slots[slot_now].level = level; saves_write(); }

void save_cleared(int level) {
	if (level < 0 || level >= 64) return;
	slots[slot_now].used = 1;
	slots[slot_now].cleared[level / 32] |= 1u << (level % 32);
	saves_write();
}
bool save_has_cleared(int slot, int level) { return level >= 0 && level < 64 && slots[slot].cleared[level / 32] >> (level % 32) & 1; }
int save_cleared_count(int slot) {
	int n = 0;
	for (int i = 0; i < 64; i++) n += save_has_cleared(slot, i);
	return n;
}
void save_kills(int kills) {
	if (kills > slots[slot_now].best) slots[slot_now].best = kills, slots[slot_now].used = 1;
}
void save_pick(int slot) { slot_now = slot; saves_write(); }
void save_erase(int slot) { memset(&slots[slot], 0, sizeof slots[slot]); saves_write(); }
