// Where can you get to from the start, walking and jumping? Prints the extent and the furthest spots.
// cc -O2 -DFAITHFUL -Isource tests/test_escape.c source/world.c source/sound.c source/nav.c -lm -o /tmp/test_escape && /tmp/test_escape romfs 14
#include "../source/world.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>

#define N 400000
static struct { float p[3]; int from; bool jump; } q[N];
static unsigned char seen[1 << 24];
static unsigned key(const float *p) {
	return ((unsigned)lrintf(p[0] * 2) * 73856093u ^ (unsigned)lrintf(p[1] * 2) * 19349663u ^ (unsigned)lrintf(p[2] * 2) * 83492791u) & 0xffffff;
}

int main(int argc, char **argv) {
	char path[256], line[256];
	int level = atoi(argv[2]);
	snprintf(path, sizeof path, "%s/levels/%02d/coll.bin", argv[1], level);
	FILE *f = fopen(path, "rb");
	uint32_t h[2];
	if (!f || fread(h, 4, 2, f) != 2) return 1;
	float *tris = malloc(h[0] * 36);
	if (fread(tris, 36, h[0], f) != h[0]) return 1;
	fclose(f);
	world_init(tris, h[0], h[1]);
	world_set_doors(argc > 3);
	snprintf(path, sizeof path, "%s/levels/%02d/level.txt", argv[1], level);
	f = fopen(path, "r");
	float s[3] = {0};
	while (fgets(line, sizeof line, f)) sscanf(line, "start %f %f %f", s, s + 1, s + 2);
	fclose(f);
	float g;
	s[1] -= PLAYER_EYE_DEFAULT;
	if (world_ground(s, &g)) s[1] = g;
	int n = 1;
	memcpy(q[0].p, s, 12); q[0].from = -1; seen[key(s)] = 1;
	float lo[3] = {1e9, 1e9, 1e9}, hi[3] = {-1e9, -1e9, -1e9};
	int at_lo[3] = {0}, at_hi[3] = {0}, fell = 0;
	for (int i = 0; i < n; i++) {
		for (int k = 0; k < 3; k++) {
			if (q[i].p[k] < lo[k]) lo[k] = q[i].p[k], at_lo[k] = i;
			if (q[i].p[k] > hi[k]) hi[k] = q[i].p[k], at_hi[k] = i;
		}
		for (int d = 0; d < 8; d++)
			for (int jump = 0; jump < 2; jump++) {
				float p[3], vy = jump ? JUMP_SPEED : 0, a = d * 0.785398f, speed = WALK_SPEED * (jump ? 1.5f : 1);
				memcpy(p, q[i].p, 12);
				for (int t = 0; t < (jump ? 150 : 12); t++) {
					float dt = 1.0f / 60;
					if (jump || t < 8) world_move(p, cosf(a) * speed * dt, sinf(a) * speed * dt);
					world_fall(p, &vy, dt);
					if (p[1] < s[1] - 15) break;
					if (jump && t > 10 && vy <= 0 && world_grounded(p)) break;
				}
				if (p[1] < s[1] - 15) { fell++; continue; }
				if (!world_grounded(p) || seen[key(p)] || n == N) continue;
				seen[key(p)] = 1;
				memcpy(q[n].p, p, 12); q[n].from = i; q[n].jump = jump; n++;
			}
	}
	printf("level %02d: %d spots, fell %d, x %.1f..%.1f y %.1f..%.1f z %.1f..%.1f (start %.1f %.1f %.1f)\n", level, n, fell, lo[0], hi[0], lo[1], hi[1], lo[2], hi[2], s[0], s[1], s[2]);
	for (int k = 0; k < 3; k += 2)
		for (int side = 0; side < 2; side++) {
			printf(" furthest %c%c:", side ? '+' : '-', "xyz"[k]);
			int chain[4000], m = 0;
			for (int i = side ? at_hi[k] : at_lo[k]; i >= 0 && m < 4000; i = q[i].from) chain[m++] = i;
			for (int j = m - 1, last = 0; j >= 0; j -= (m / 14) + 1) printf(" %s(%.1f %.1f %.1f)", q[chain[j]].jump ? "^" : "", q[chain[j]].p[0], q[chain[j]].p[1], q[chain[j]].p[2]), (void)last;
			printf("\n");
		}
	return 0;
}
