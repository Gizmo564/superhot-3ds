// empty views of the level, for artwork:  rooms romfs outdir
#define W 2048
#define H 2048
#define main demo_main
#include "demo.c"
#undef main

static void save(const char *dir, int n) {
	render(0, 0);
	char path[600];
	snprintf(path, sizeof path, "%s/%02d.rgb", dir, n);
	FILE *f = fopen(path, "wb");
	fwrite(img, 1, sizeof img, f);
	fclose(f);
}

int main(int argc, char **argv) {
	load(argv);
	load_meshes(argv[1]);
	first_person = false;
	game_reset(FOES_PISTOLS);
	{ SoundEvent drop[MAX_SOUNDS]; game_sounds(drop); }
	for (int i = 0; i < MAX_ENEMIES; i++) enemy[i].present = false;
	// search the floor for the longest sightlines, keeping the views different from each other
	static struct { float len, x, y, z, a; } c[40000];
	int nc = 0, count = 0;
	float cx = 0, cz = 0;
	for (int i = 0; i < (int)ns; i++) { cx += sp[i].x / ns; cz += sp[i].z / ns; }
	// only spots between the enemies' starting places and the player's, which are indoors
	float lo[2] = {feet[0], feet[2]}, hi[2] = {feet[0], feet[2]};
	for (int i = 0; i < (int)ns; i++) {
		lo[0] = fminf(lo[0], sp[i].x), hi[0] = fmaxf(hi[0], sp[i].x);
		lo[1] = fminf(lo[1], sp[i].z), hi[1] = fmaxf(hi[1], sp[i].z);
	}
	for (float x = lo[0]; x <= hi[0]; x += 0.7f)
		for (float z = lo[1]; z <= hi[1]; z += 0.7f) {
			float q[3] = {x, feet[1] + 0.5f, z}, g;
			if (!world_ground(q, &g) || fabsf(g - feet[1]) > 0.3f) continue;
			bool closed = true; // walls on every side
			for (int d = 0; d < 8; d++) {
				float dir[3] = {sinf(d * 0.785f), 0, cosf(d * 0.785f)}, head[3] = {x, g + 1.2f, z};
				closed &= world_ray(head, dir, 30, 0) < 29;
			}
			if (!closed) continue;
			for (int d = 0; d < 16 && nc < 40000; d++) {
				float a = d * 0.3927f, len = 0;
				for (int side = -1; side <= 1; side++) { // three rays, so the middle of the picture is open
					float dir[3] = {sinf(a + side * 0.3f), 0, cosf(a + side * 0.3f)}, head[3] = {x, g + 1.6f, z};
					len += fminf(world_ray(head, dir, 30, 0), 14);
				}
				c[nc].len = len, c[nc].x = x, c[nc].y = g, c[nc].z = z, c[nc++].a = a;
			}
		}
	int used[12];
	while (count < 12) {
		int best = -1;
		for (int i = 0; i < nc; i++) {
			if (best >= 0 && c[i].len <= c[best].len) continue;
			bool near = false;
			for (int k = 0; k < count; k++) {
				int u = used[k];
				near |= hypotf(c[i].x - c[u].x, c[i].z - c[u].z) < 5 && cosf(c[i].a - c[u].a) > 0.3f;
			}
			if (!near) best = i;
		}
		if (best < 0) break;
		used[count] = best;
		float head[3] = {c[best].x, c[best].y + 1.6f, c[best].z}, to[3] = {c[best].x + sinf(c[best].a), c[best].y + 1.45f, c[best].z + cosf(c[best].a)};
		look(head, to);
		save(argv[2], count++);
	}
	// from above, with everything higher than head height cut away
	uint32_t kept = 0;
	for (uint32_t i = 0; i + 2 < level.n; i += 3) {
		float top = fmaxf(level.v[i].p[1], fmaxf(level.v[i + 1].p[1], level.v[i + 2].p[1]));
		float low = fminf(level.v[i].p[1], fminf(level.v[i + 1].p[1], level.v[i + 2].p[1]));
		if (low > feet[1] + 2.2f || (top > feet[1] + 6 && low > feet[1] + 1.5f)) continue;
		memcpy(level.v + kept, level.v + i, 3 * sizeof(PV));
		kept += 3;
	}
	level.n = kept;
	for (int d = 0; d < 4; d++) {
		float a = d * 1.5708f + 0.785f, head[3] = {cx + 17 * sinf(a), feet[1] + 22, cz + 17 * cosf(a)}, to[3] = {cx, feet[1], cz};
		look(head, to);
		save(argv[2], count++);
	}
	printf("%d views\n", count);
	return 0;
}
