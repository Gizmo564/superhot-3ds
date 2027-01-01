// Every level in turn: data loads, you and the enemies have floor, the waves all come, and the pyramid can be taken.
// gcc -O2 -Wall -Isource tests/test_levels.c source/world.c source/sound.c -lm -o /tmp/test_levels && /tmp/test_levels romfs
#include "world.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "glass.h"
#include "nav.h"

static int fails;
#define CHECK(ok, ...) do { if (!(ok)) { fails++; printf("FAIL %s: ", name); printf(__VA_ARGS__); printf("\n"); } } while (0)
static FILE *openf(const char *dir, int level, const char *file) {
	char path[512];
	if (level < 0) snprintf(path, sizeof path, "%s/%s", dir, file);
	else snprintf(path, sizeof path, "%s/levels/%02d/%s", dir, level, file);
	return fopen(path, "rb");
}
static void *block(FILE *f, size_t n) {
	void *p = malloc(n);
	if (!p || fread(p, 1, n, f) != n) exit(1);
	return p;
}

int main(int argc, char **argv) {
	Model m = {0};
	FILE *f = openf(argv[1], -1, "enemy.bin");
	uint32_t h[4];
	if (!f || fseek(f, 4, SEEK_SET) || fread(h, 4, 4, f) != 4) return 1;
	m.nv = h[0]; m.nshards = h[1]; m.nframes = h[3];
	m.shard = block(f, h[1] * sizeof(Range));
	m.clip = block(f, h[2] * sizeof(Clip));
	m.hand = block(f, h[3] * 48);
	m.pose = block(f, (size_t)h[3] * h[0] * sizeof(PoseVtx));
	fclose(f);

	char name[40];
	int level = 0;
	FILE *list = openf(argv[1], -1, "levels/list.txt");
	for (; fgets(name, sizeof name, list); level++) {
		name[strcspn(name, "\n")] = 0;
		uint32_t n[2], ns;
		f = openf(argv[1], level, "coll.bin");
		if (!f || fread(n, 4, 2, f) != 2) return 1;
		float *tris = block(f, n[0] * 36);
		fclose(f);
		if (!world_init(tris, n[0], n[1])) return 1;
		static uint32_t range[MAX_PANES][2];
		uint32_t glass_end;
		char gpath[512];
		snprintf(gpath, sizeof gpath, "%s/levels/%02d/glass.bin", argv[1], level);
		int npanes = read_glass(gpath, range, &glass_end);
		game_glass(npanes, range);
		snprintf(gpath, sizeof gpath, "%s/levels/%02d/nav.bin", argv[1], level);
		FILE *nf = fopen(gpath, "rb");
		nav_load(nf);
		if (nf) fclose(nf);
		float spawn[4], start[3], ground;
		uint32_t lvl[2];
		f = openf(argv[1], level, "level_full.bin");
		if (!f || fread(lvl, 4, 2, f) != 2 || fread(spawn, 4, 4, f) != 4) return 1;
		fclose(f);
		start[0] = spawn[0]; start[1] = spawn[1] - PLAYER_EYE_DEFAULT; start[2] = spawn[2];
		bool floor = world_ground(start, &ground);
		CHECK(floor, "no floor under the start");
		if (floor) start[1] = ground;
		static Spawn sp[MAX_SPAWNS];
		f = openf(argv[1], level, "spawns.bin");
		if (!f || fread(&ns, 4, 1, f) != 1 || ns > MAX_SPAWNS || fread(sp, sizeof(Spawn), ns, f) != ns) return 1;
		fclose(f);
		static Gate gate;
		gate = (Gate){0};
		game_init(&m, sp, ns, &gate);
		int give;
		f = openf(argv[1], level, "level.txt");
		game_level(f, start, spawn[3], &give);
		fclose(f);
		game_loadout(give, false, start, spawn[3]);
		game_reset(FOES_LEVEL);

		// stand well out of the way and break whoever is there until nobody is left
		float away[3] = {start[0], start[1] - 50, start[2]}, ahead[3] = {0, 0, 1}, p[3], yaw, appear;
		int waves = 0, most = 0, floating = 0;
		for (int round = 0; round < 30 && game_enemies_left(); round++) {
			for (int s = 0; s < 120; s++) game_update(1.0f / 60, 1.0f / 60, away, 1.6f, ahead);
			int here = 0;
			Pose pose;
			for (int i = 0; i < MAX_SPAWNS; i++) {
				if (!game_enemy(i, &pose, p, &yaw, &appear)) continue;
				float g;
				floating += !(world_ground(p, &g) && fabsf(g - p[1]) < 0.6f);
				here++;
				game_break(i, start);
			}
			if (here > most) most = here;
			waves += here > 0;
		}
		for (int s = 0; s < 60; s++) game_update(1.0f / 60, 1.0f / 60, away, 1.6f, ahead);
		CHECK(!game_enemies_left(), "%d enemies never came", game_enemies_left());
		CHECK(most <= MAX_ENEMIES, "%d at once", most);
		// 99DOG1 and 22HACKER end by their scripts (test_flows); the last scene by the head shot (test_ending)
		if (level != 29 && level != 12 && level != 19) {
			CHECK(game_ending() >= 0 && game_prize(), "no pyramid");
			const float *prize = game_prize();
			float feet[3] = {prize[0], prize[1] - 1.1f, prize[2]};
			CHECK(game_grab(feet, ahead), "pyramid cannot be taken");
		}
		printf("%2d %-14s %2u enemies in %d turns, %d at most, %d with no floor under them, %d items, gates %.0f\n",
		       level + 1, name, ns, waves, most, floating, game_items((ItemDraw[MAX_ITEM_DRAWS]){{0}}), game_doors());
		free(tris);
	}
	printf("%d levels, %d failures\n", level, fails);
	return fails != 0;
}
