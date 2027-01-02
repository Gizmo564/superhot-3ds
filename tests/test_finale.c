// the last level, played through: walk to the trigger, jump into the core four times, jump from above, clear the room
#include "../source/nav.h"
#include "../source/world.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static int bad;
static void check(bool ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad += !ok; }

static void *slurp(const char *path, long *n) {
	FILE *f = fopen(path, "rb");
	fseek(f, 0, SEEK_END);
	*n = ftell(f);
	rewind(f);
	void *p = malloc(*n);
	fread(p, 1, *n, f);
	fclose(f);
	return p;
}

int main(int argc, char **argv) {
	static Model m; // no shapes: only the rules are tested
	static Range shard[1];
	static Clip clip[CLIP_COUNT];
	static float hand[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
	static PoseVtx pose[1];
	m.shard = shard; m.clip = clip; m.hand = hand; m.pose = pose; m.nframes = 1;
	for (int i = 0; i < CLIP_COUNT; i++) clip[i] = (Clip){0, 1, 1};
	char path[256];
	long n;
	sprintf(path, "%s/levels/28/coll.bin", argv[1]);
	uint8_t *c = slurp(path, &n);
	world_init((float *)(c + 8), ((uint32_t *)c)[0], ((uint32_t *)c)[1]);
	sprintf(path, "%s/levels/28/nav.bin", argv[1]);
	FILE *f = fopen(path, "rb");
	nav_load(f);
	fclose(f);
	static const Gate gate;
	game_init(&m, NULL, 0, &gate);
	sprintf(path, "%s/levels/28/finale.txt", argv[1]);
	f = fopen(path, "r");
	game_finale(f);
	fclose(f);
	game_reset(FOES_LEVEL);

	float eye[3], yaw, pitch, feet[3], y;
	const float core[3] = {6.25f, 2.43f, -2.9f};
	check(game_warp(eye, &yaw, &pitch) && game_phase() == -1, "you begin before the first fight");
	memcpy(feet, eye, 12); feet[1] -= 1.6f;
	check(world_ground(feet, &y) && y > feet[1] - 0.6f, "with a floor under you");
	check(game_standing() == 0 && !game_swap_ready(), "nobody there, nothing to jump into yet");
	float look[3] = {0, 0, 1};
	float walk[3] = {feet[0], feet[1], feet[2]}, g;
	for (int i = 0; i < 400 && walk[2] < -18; i++) { // on foot: nothing may shut the corridor
		world_move(walk, 0, 0.1f);
		float probe[3] = {walk[0], walk[1] + 0.7f, walk[2]};
		if (world_ground(probe, &g)) walk[1] = g;
	}
	check(walk[2] >= -18, "the corridor can be walked into the fight");
	feet[2] = -20;
	game_update(0.02f, 0.02f, feet, 1.6f, look);
	check(game_phase() == 0 && game_standing() >= 1, "walking on starts it");

	for (int stage = 0; stage < 4; stage++) {
		for (int i = 0; i < 900; i++) { // let the cooldown run, and break everyone who comes
			game_update(0.03f, 0.03f, feet, 1.6f, look);
			for (int k = 0; k < MAX_SPAWNS; k++) if (i % 30 == 29) game_break(k, feet);
			if (game_player_hit()) game_reset(FOES_LEVEL), game_warp(eye, &yaw, &pitch), memcpy(feet, eye, 12), feet[1] -= 1.6f, feet[2] += stage == 0 ? 20 : 0;
		}
		check(game_swap_ready(), "the jump is ready");
		check(!game_won(), "and killing alone does not finish the level");
		float head[3] = {feet[0], feet[1] + 1.6f, feet[2]}, d[3] = {core[0] - head[0], core[1] - head[1], core[2] - head[2]};
		float len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
		for (int k = 0; k < 3; k++) d[k] /= len;
		float y2 = 0;
		bool in = game_swap(feet, head, d, &y2);
		check(in && game_phase() == stage + 1, "aimed at the core, L+R jumps in");
		if (!in) { printf("stuck in fight %d\n", stage); return 1; }
		check(game_warp(eye, &yaw, &pitch), "and puts you somewhere new");
		memcpy(feet, eye, 12); feet[1] -= 1.6f;
		if (stage < 3) {
			check(world_ground(feet, &y) && y > feet[1] - 0.6f, "on a floor");
			check(!game_swap_ready(), "with the jump on cooldown");
			check(game_standing() > 0, "against a new lot");
		}
	}
	check(game_hover() && game_swap_ready() && game_standing() > 0, "then held above the core, looking down on them");
	float fw[3] = {cosf(pitch) * -sinf(yaw), sinf(pitch), cosf(pitch) * -cosf(yaw)}, y2 = 0;
	check(game_swap(feet, eye, fw, &y2) && game_phase() == 5, "jumping from there drops you in");
	check(game_warp(eye, &yaw, &pitch), "to the floor under it");
	memcpy(feet, eye, 12); feet[1] -= 1.6f;
	check(world_ground(feet, &y) && y > feet[1] - 0.6f, "which is there");
	int most = 0, frames = 0;
	for (; frames < 4000 && game_taken() < 0; frames++) {
		game_update(0.03f, 0.03f, feet, 1.6f, look);
		if (game_standing() > most) most = game_standing();
		for (int k = 0; k < MAX_SPAWNS; k++) if (frames % 40 == 39) game_break(k, feet);
	}
	check(!game_player_hit(), "nothing can hurt you there");
	check(most <= MAX_ENEMIES, "never more than eight at once");
	check(game_taken() >= 0, "and when the last one breaks the level is over");
	printf("%d killed, %d failures\n", game_kills(), bad);
	return bad > 0;
}
