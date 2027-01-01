// The car in 06JUMP: wait for it and you are run over; a jump timed right gets you over it.
// gcc -O2 -Isource tests/test_car.c source/world.c source/sound.c source/nav.c -lm -o /tmp/test_car && /tmp/test_car romfs
#include "../source/world.h"
#include <math.h>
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
	snprintf(path, sizeof path, "%s/levels/05/coll.bin", argv[1]);
	FILE *f = fopen(path, "rb");
	uint32_t h[2];
	if (fread(h, 4, 2, f) != 2) return 1;
	float *tris = malloc(h[0] * 36);
	if (fread(tris, 36, h[0], f) != h[0]) return 1;
	fclose(f);
	world_init(tris, h[0], h[1]);
	static const Gate gate;
	game_init(&m, NULL, 0, &gate);
	snprintf(path, sizeof path, "%s/levels/05/level.txt", argv[1]);
	f = fopen(path, "r");
	const float start[3] = {8.189f, 1.975f, 26.846f}, look[3] = {1, 0, 0};
	int give = -1;
	game_level(f, start, -1.592f, &give);
	fclose(f);

	int over = 0, tried = 0, standing_hit = 0;
	for (int dir = -1; dir < 2; dir++)   // backing off, on the spot, running at it
		for (int hold = 0; hold < 2; hold++)
			for (float when = -0.02f; when < 1.333f; when += 0.02f) { // below zero: never jump
				game_reset(FOES_OFF);
				float feet[3] = {start[0], start[1], start[2]}, vy = 0, air = -1, car = 0;
				bool jumped = false;
				for (int i = 0; i < 1200 && car < 1.4f && !game_player_hit(); i++) {
					float dt = 1.0f / 60;
					if (!jumped && when >= 0 && car >= when) jumped = true, vy = JUMP_SPEED, air = 0;
					if (air >= 0) air += dt;
					bool slomo = hold && air > SLOMO_AFTER;
					float mdt = slomo ? dt * SLOMO_SCALE : dt;
					if (air >= 0) world_move(feet, dir * WALK_SPEED * 1.5f * mdt, 0);
					world_fall(feet, &vy, mdt);
					if (air > 0.2f && world_grounded(feet)) air = -1;
					float ts = slomo ? SLOMO_SCALE : air >= 0 ? 0.75f : 1; // on the ground, walking pace: the worst case
					car += dt * ts;
					game_update(dt * ts, dt, feet, 1.6f, look);
				}
				if (when < 0) standing_hit += game_player_hit();
				else tried++, over += !game_player_hit();
			}
	printf("%s standing there, the car runs you over\n", standing_hit == 6 ? "ok  " : "FAIL");
	printf("%s a timed jump gets you over (%d of %d tries)\n", over ? "ok  " : "FAIL", over, tried);
	return standing_hit != 6 || !over;
}
