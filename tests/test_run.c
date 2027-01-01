// Every level one after another: break everyone, take the prize, watch the replay, go on. Catches memory faults.
// cc -g -O1 -fsanitize=address,undefined -DFAITHFUL -Isource tests/test_run.c source/world.c source/sound.c source/nav.c -lm -o /tmp/test_run && /tmp/test_run romfs
#include "../source/world.h"
#include "../source/nav.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

static FILE *in(const char *dir, int level, const char *name) {
	char path[256];
	snprintf(path, sizeof path, "%s/levels/%02d/%s", dir, level, name);
	return fopen(path, "rb");
}

int main(int argc, char **argv) {
	static Model m; // no shapes: only the rules are tested
	static Range shard[1];
	static Clip clip[CLIP_COUNT];
	static float hand[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
	static PoseVtx pose[1];
	m.shard = shard; m.clip = clip; m.hand = hand; m.pose = pose; m.nframes = 1;
	for (int i = 0; i < CLIP_COUNT; i++) clip[i] = (Clip){0, 1, 1};
	Vtx *dyn = malloc(MAX_DYN_VERTS * sizeof *dyn);
	float *kept = NULL;
	int stuck = 0;
	srand(argc > 2 ? atoi(argv[2]) : 1);
	for (int level = 0; level < 30; level++) {
		float spawn[4] = {0}, start[3];
		FILE *f = in(argv[1], level, "level_full.bin");
		if (!f) break;
		fseek(f, 8, SEEK_SET);
		fread(spawn, 4, 4, f);
		fclose(f);
		f = in(argv[1], level, "coll.bin");
		uint32_t h[2];
		fread(h, 4, 2, f);
		float *tris = malloc(h[0] * 36);
		fread(tris, 36, h[0], f);
		fclose(f);
		world_init(tris, h[0], h[1]);
		free(kept);
		kept = tris;
		f = in(argv[1], level, "nav.bin");
		nav_load(f);
		if (f) fclose(f);
		static Spawn spawns[MAX_SPAWNS];
		uint32_t n = 0;
		f = in(argv[1], level, "spawns.bin");
		fread(&n, 4, 1, f);
		fread(spawns, sizeof(Spawn), n, f);
		fclose(f);
		static const Gate gate;
		game_init(&m, spawns, n, &gate);
		f = in(argv[1], level, "finale.txt");
		game_finale(f);
		if (f) fclose(f);
		for (int k = 0; k < 3; k++) start[k] = spawn[k];
		start[1] -= PLAYER_EYE_DEFAULT;
		float g;
		if (world_ground(start, &g)) start[1] = g;
		f = in(argv[1], level, "level.txt");
		int give = -1;
		game_level(f, start, spawn[3], &give);
		fclose(f);
		game_loadout(give, false, start, spawn[3]);
		game_reset(FOES_LEVEL);

		float feet[3] = {start[0], start[1], start[2]}, vy = 0, yaw = spawn[3], cam[3];
		int frame = 0, clear;
		for (; frame < 40000; frame++) {
			float look[3] = {-sinf(yaw), 0, -cosf(yaw)};
			if (frame % 90 == 0) yaw += (rand() % 628) / 100.0f;
			world_move(feet, look[0] / 120, look[2] / 120);
			world_fall(feet, &vy, 1.0f / 60);
			if (feet[1] < start[1] - 10 || game_player_hit()) { for (int k = 0; k < 3; k++) feet[k] = start[k]; game_reset(FOES_LEVEL); }
			cam[0] = feet[0]; cam[1] = feet[1] + 1.6f; cam[2] = feet[2];
			game_update(1.0f / 60, 1.0f / 60, feet, 1.6f, look);
			if (frame % 100 == 99)
				for (int k = 0; k < MAX_SPAWNS; k++) { Pose q; float p[3], y, a; if (game_enemy(k, &q, p, &y, &a) && game_break(k, cam)) break; }
			if (!game_enemies_left() && frame % 40 == 0 && game_taken() < 0) game_grab(game_prize() ? game_prize() : cam, cam);
			game_record(1.0f / 60, 1.0f / 60, feet, 1.6f, yaw, 0);
			int v = game_vertices(dyn, cam, &clear);
			v += game_shadows(dyn + v);
			game_flashes(dyn + v, look, look);
			if (game_taken() > 2) break;
		}
		if (frame == 40000) stuck++;
		int shown = 0;
		float eye, pitch;
		if (game_replay_start())
			for (; shown < 100000 && game_replay_step(1.0f / 30, feet, &eye, &yaw, &pitch); shown++) {
				int v = game_vertices(dyn, cam, &clear);
				v += game_shadows(dyn + v);
			}
		printf("level %02d: %s after %d frames, %d replayed\n", level, frame < 40000 ? "cleared" : "not cleared", frame, shown);
		fflush(stdout);
	}
	return 0;
}
