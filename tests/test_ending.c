// the hacker's room: only a shot to the head is taken, and it ends the game
#include "../source/nav.h"
#include "../source/world.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static int bad;
static void check(bool ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad += !ok; }

int main(int argc, char **argv) {
	static Model m;
	static Range shard[1];
	static Clip clip[CLIP_COUNT];
	static float hand[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
	static PoseVtx pose[1];
	m.shard = shard; m.clip = clip; m.hand = hand; m.pose = pose; m.nframes = 1;
	for (int i = 0; i < CLIP_COUNT; i++) clip[i] = (Clip){0, 1, 1};
	char path[256];
	sprintf(path, "%s/levels/29/coll.bin", argv[1]);
	FILE *f = fopen(path, "rb");
	uint32_t n[2];
	fread(n, 4, 2, f);
	float *tris = malloc(n[0] * 36);
	fread(tris, 36, n[0], f);
	fclose(f);
	world_init(tris, n[0], n[1]);
	sprintf(path, "%s/levels/29/nav.bin", argv[1]);
	f = fopen(path, "rb");
	nav_load(f);
	fclose(f);
	float start[4];
	sprintf(path, "%s/levels/29/level_full.bin", argv[1]);
	f = fopen(path, "rb");
	fseek(f, 8, SEEK_SET);
	fread(start, 4, 4, f);
	fclose(f);
	static Spawn spawns[MAX_SPAWNS];
	sprintf(path, "%s/levels/29/spawns.bin", argv[1]);
	f = fopen(path, "rb");
	uint32_t ns;
	fread(&ns, 4, 1, f);
	fread(spawns, sizeof(Spawn), ns, f);
	fclose(f);
	static const Gate gate;
	game_init(&m, spawns, 1, &gate);
	float feet[3] = {start[0], start[1] - 1.6f, start[2]}, y;
	check(world_ground(feet, &y) && y > feet[1] - 0.7f, "a floor to stand on");
	feet[1] = y;
	int give;
	sprintf(path, "%s/levels/29/level.txt", argv[1]);
	f = fopen(path, "r");
	game_level(f, feet, start[3], &give);
	fclose(f);
	game_finale(NULL);
	game_reset(FOES_LEVEL);
	Pose p;
	float at[3], yaw, appear, look[3] = {1, 0, 0};
	check(game_enemy(0, &p, at, &yaw, &appear), "the hacker is there");
	printf("him %.2f %.2f %.2f you %.2f %.2f %.2f\n", at[0], at[1], at[2], feet[0], feet[1], feet[2]);
	// from where you arrive a partition hides him; the way round is open (a flood fill found this spot, 10 steps on)
	feet[0] = -137.94f; feet[2] = -17.40f;
	world_ground(feet, &feet[1]);
	float eye[3] = {feet[0], feet[1] + 1.6f, feet[2]};
	float d[3] = {at[0] - eye[0], at[1] + 1.65f - eye[1], at[2] - eye[2]}, len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
	for (int k = 0; k < 3; k++) d[k] /= len;
	float ny;
	check(world_ray(eye, d, len, &ny) >= len - 0.3f, "in plain sight");
	float wide[3] = {1, 0, 0};
	check(!game_attack(eye, wide) && game_hint(), "a shot at anything else is refused");
	check(!game_throw(eye, d), "so is throwing the gun");
	check(!game_swap_ready(), "and swapping");
	check(game_attack(eye, d), "the head shot fires");
	for (int i = 0; i < 600 && game_taken() < 2; i++) game_update(0.03f, 0.03f, feet, 1.6f, look);
	check(game_enemies_left() == 0, "he breaks");
	check(game_taken() >= 2, "and that ends the game");
	return bad > 0;
}
