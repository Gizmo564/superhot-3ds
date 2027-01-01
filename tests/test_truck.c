// The truck in TirAlley: stand where you start and it hits you; back into the side opening and it misses.
// cc -O2 -DFAITHFUL -Isource tests/test_truck.c source/world.c source/sound.c source/nav.c -lm -o /tmp/test_truck && /tmp/test_truck romfs
#include "../source/world.h"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
	static Model m; // no shapes: only the rules are tested
	static Range shard[1];
	static Clip clip[CLIP_COUNT];
	static float hand[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
	static PoseVtx pose[1];
	m.shard = shard; m.clip = clip; m.hand = hand; m.pose = pose; m.nframes = 1;
	for (int i = 0; i < CLIP_COUNT; i++) clip[i] = (Clip){0, 1, 1};
	char path[256];
	snprintf(path, sizeof path, "%s/levels/10/coll.bin", argv[1]);
	FILE *f = fopen(path, "rb");
	uint32_t h[2];
	if (!f || fread(h, 4, 2, f) != 2) return 1;
	float *tris = malloc(h[0] * 36);
	if (fread(tris, 36, h[0], f) != h[0]) return 1;
	fclose(f);
	world_init(tris, h[0], h[1]);
	static const Gate gate;
	game_init(&m, NULL, 0, &gate);
	snprintf(path, sizeof path, "%s/levels/10/level.txt", argv[1]);
	f = fopen(path, "r");
	const float start[3] = {10.177f, 1.0f, -0.484f}, look[3] = {-1, 0, 0};
	int give = -1;
	game_level(f, start, -1.529f, &give);
	fclose(f);

	int fail = 0;
	for (int go = 0; go < 2; go++) {
		game_reset(FOES_OFF);
		float feet[3] = {start[0], start[1], start[2]}, vy = 0;
		for (int i = 0; i < 400 && !game_player_hit(); i++) {
			if (go) world_move(feet, -0.92f * WALK_SPEED / 60, -0.38f * WALK_SPEED / 60);
			world_fall(feet, &vy, 1.0f / 60);
			game_update(1.0f / 60, 1.0f / 60, feet, 1.6f, look);
		}
		bool want = !go;
		printf("%s %s\n", game_player_hit() == want ? "ok  " : "FAIL", go ? "the side opening gets you clear" : "standing there, the truck runs you over");
		fail |= game_player_hit() != want;
	}
	return fail;
}
