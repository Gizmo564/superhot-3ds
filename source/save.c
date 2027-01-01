#include "save.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define MAGIC 0x53334853u // "SH3S"
// the secrets come last, so that a file written before there were any still loads
typedef struct { uint32_t magic, now; SaveSlot slot[SLOTS]; uint32_t secrets[SLOTS]; float times[SLOTS][32]; } File;
static uint32_t secrets[SLOTS]; // one bit for each level
static float times[SLOTS][32];  // fastest in game time, in seconds

bool write_safely(const char *path, const void *data, size_t n) {
	char tmp[264], bak[264];
	snprintf(tmp, sizeof tmp, "%s.tmp", path);
	snprintf(bak, sizeof bak, "%s.bak", path);
	FILE *f = fopen(tmp, "wb");
	if (!f) return false;
	bool ok = fwrite(data, 1, n, f) == n;
	ok = fclose(f) == 0 && ok;
	if (!ok) return false; // a full card: the old file stays
	remove(bak);           // the 3DS will not rename over a file
	rename(path, bak);
	return rename(tmp, path) == 0;
}

SaveSlot slots[SLOTS];
int slot_now;
static char where[256];

static bool read_saves(const char *path) {
	File file;
	FILE *f = fopen(path, "rb");
	if (!f) return false;
	size_t n = fread(&file, 1, sizeof file, f);
	fclose(f);
	if (n >= offsetof(File, secrets) && file.magic == MAGIC) {
		if (n >= offsetof(File, times)) memcpy(secrets, file.secrets, sizeof secrets);
		if (n == sizeof file) memcpy(times, file.times, sizeof times);
		memcpy(slots, file.slot, sizeof slots);
		slot_now = file.now < SLOTS ? file.now : 0;
		return true;
	}
	if (n == 4) { // before 0.13.0 the file was just the level number
		int32_t level;
		memcpy(&level, &file, 4);
		slots[0].used = 1;
		slots[0].level = level;
		return true;
	}
	return false;
}

void saves_load(const char *path, int level_count) {
	snprintf(where, sizeof where, "%s", path);
	memset(slots, 0, sizeof slots);
	memset(secrets, 0, sizeof secrets);
	memset(times, 0, sizeof times);
	slot_now = 0;
	if (!read_saves(where)) { // cut short or gone: the one before it
		char bak[264];
		snprintf(bak, sizeof bak, "%s.bak", where);
		read_saves(bak);
	}
	for (int i = 0; i < SLOTS; i++)
		if (slots[i].level < 0 || slots[i].level >= level_count) slots[i].level = 0;
}

void saves_move(const char *path) { snprintf(where, sizeof where, "%s", path); saves_write(); }
void saves_write(void) {
	File file = {MAGIC, slot_now, {slots[0], slots[1], slots[2]}, {secrets[0], secrets[1], secrets[2]}};
	memcpy(file.times, times, sizeof times);
	write_safely(where, &file, sizeof file);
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
void save_secret(int level) {
	if (level < 0 || level >= 32) return;
	slots[slot_now].used = 1;
	secrets[slot_now] |= 1u << level;
	saves_write();
}
int save_secret_count(int slot) {
	int n = 0;
	for (int i = 0; i < 32; i++) n += secrets[slot] >> i & 1;
	return n;
}
void save_kills(int kills) {
	if (kills <= slots[slot_now].best) return;
	slots[slot_now].best = kills, slots[slot_now].used = 1;
	saves_write(); // at once: the console can be shut mid-run
}
void save_time(int level, float seconds) {
	if (level < 0 || level >= 32 || seconds <= 0) return;
	if (times[slot_now][level] > 0 && times[slot_now][level] <= seconds) return;
	times[slot_now][level] = seconds;
	saves_write();
}
float save_best_time(int level) { return level >= 0 && level < 32 ? times[slot_now][level] : 0; }
void save_pick(int slot) { slot_now = slot; saves_write(); }
void save_erase(int slot) { memset(&slots[slot], 0, sizeof slots[slot]); secrets[slot] = 0; memset(times[slot], 0, sizeof times[slot]); saves_write(); }
