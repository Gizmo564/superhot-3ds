// dumps what the game would draw in a few situations, for tests/render.py
#include "world.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static FILE *openf(const char *dir, const char *name) {
	char path[512];
	snprintf(path, sizeof path, "%s/%s", dir, name);
	FILE *f = fopen(path, "rb");
	if (!f) { printf("missing %s\n", path); exit(1); }
	return f;
}
static void *block(FILE *f, size_t n) {
	void *p = malloc(n);
	if (!p || fread(p, 1, n, f) != n) exit(1);
	return p;
}

static Model m;
static Spawn sp[MAX_ENEMIES];
static Gate gate;
static float feet[3], eye;
static uint32_t ns;
static void load(char **argv) {
	char path[512];
	snprintf(path, sizeof path, "%s/coll.bin", argv[1]);
	FILE *f = fopen(path, "rb");
	uint32_t n, door_first;
	if (!f || fread(&n, 4, 1, f) != 1 || fread(&door_first, 4, 1, f) != 1) exit(1);
	float *t = malloc(n * 36), spawn[4];
	if (fread(t, 36, n, f) != n || !world_init(t, n, door_first)) exit(1);
	fclose(f);
	snprintf(path, sizeof path, "%s/level_full.bin", argv[1]);
	f = fopen(path, "rb");
	fseek(f, 8, SEEK_SET);
	if (fread(spawn, 4, 4, f) != 4) exit(1);
	fclose(f);

	feet[0] = spawn[0]; feet[1] = spawn[1] - 1.6f; feet[2] = spawn[2]; float g = 0;
	bool floor = world_ground(feet, &g);
	if (floor) feet[1] = g;
	eye = spawn[1] - g > 1.4f && spawn[1] - g < 1.8f ? spawn[1] - g : 1.6f;

	uint32_t h[4];
	f = openf(argv[1], "enemy.bin");
	fseek(f, 4, SEEK_SET);
	if (fread(h, 4, 4, f) != 4) exit(1);
	m.nv = h[0]; m.nshards = h[1]; m.nframes = h[3];
	m.shard = block(f, h[1] * sizeof(Range));
	m.clip = block(f, h[2] * sizeof(Clip));
	m.hand = block(f, h[3] * 12);
	m.pose = block(f, (size_t)h[3] * h[0] * sizeof(PoseVtx));
	fclose(f);
	f = openf(argv[1], "gun.bin");
	if (fread(&m.gun_nv, 4, 1, f) != 1) exit(1);
	m.gun = block(f, m.gun_nv * sizeof(Vtx));
	fclose(f);
	f = openf(argv[1], "bullet.bin");
	if (fread(&m.bullet_nv, 4, 1, f) != 1) exit(1);
	m.bullet = block(f, m.bullet_nv * sizeof(Vtx));
	fclose(f);
	f = openf(argv[1], "doors.bin");
	float hx[2][2];
	for (int k = 0; k < 2; k++) {
		float hinge[4], c[4];
		uint32_t cnt[2];
		if (fread(hinge, 4, 4, f) != 4 || fread(c, 4, 4, f) != 4 || fread(cnt, 4, 2, f) != 2) exit(1);
		fseek(f, cnt[0] * 16 + ((cnt[1] * 2 + 3) & ~3u), SEEK_CUR);
		hx[k][0] = hinge[0]; hx[k][1] = hinge[2];
	}
	gate = (Gate){hx[0][0], hx[0][1], hx[1][0], hx[1][1]};
	fclose(f);
	f = openf(argv[1], "spawns.bin");
	if (fread(&ns, 4, 1, f) != 1 || ns > MAX_ENEMIES || fread(sp, sizeof(Spawn), ns, f) != ns) exit(1);
	fclose(f);
	game_init(&m, sp, ns, &gate);
}

static FILE *out;
static Vtx v[MAX_DYN_VERTS];

static void dump(float yaw, float pitch) {
	float head[3] = {feet[0], feet[1] + eye, feet[2]}, p[3], eyaw, open = game_doors();
	fwrite(head, 4, 3, out); fwrite(&yaw, 4, 1, out); fwrite(&pitch, 4, 1, out); fwrite(&open, 4, 1, out);
	uint32_t n = 0, frame;
	for (int i = 0; i < MAX_ENEMIES; i++) n += game_enemy(i, &frame, p, &eyaw);
	fwrite(&n, 4, 1, out);
	for (int i = 0; i < MAX_ENEMIES; i++)
		if (game_enemy(i, &frame, p, &eyaw)) { fwrite(&frame, 4, 1, out); fwrite(p, 4, 3, out); fwrite(&eyaw, 4, 1, out); }
	int clear, c = game_vertices(v, &clear);
	fwrite(&c, 4, 1, out); fwrite(&clear, 4, 1, out); fwrite(v, sizeof(Vtx), c, out);
}

// the nearest enemy with a clear line to the player's head
static int nearest(float *yaw, float *dist) {
	float head[3] = {feet[0], feet[1] + eye, feet[2]}, p[3], eyaw, best = 1e9f;
	uint32_t frame;
	int which = -1;
	for (int i = 0; i < MAX_ENEMIES; i++) {
		if (!game_enemy(i, &frame, p, &eyaw)) continue;
		float d[3] = {p[0] - head[0], p[1] + 1.2f - head[1], p[2] - head[2]}, len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
		for (int k = 0; k < 3; k++) d[k] /= len;
		if (len < best && world_ray(head, d, len, 0) >= len - 0.1f) { best = len; which = i; *yaw = atan2f(-d[0], -d[2]); }
	}
	*dist = best;
	return which;
}

int main(int argc, char **argv) {
	load(argv);
	out = fopen(argv[2], "wb");
	float spawn_yaw, yaw, dist;
	char path[512];
	snprintf(path, sizeof path, "%s/level_full.bin", argv[1]);
	FILE *f = fopen(path, "rb");
	fseek(f, 20, SEEK_SET);
	if (fread(&spawn_yaw, 4, 1, f) != 1) return 1;
	fclose(f);

	game_reset(FOES_PISTOLS);
	dump(spawn_yaw, 0); // 1: the start of the level
	for (int s = 0; s < 600 && !(nearest(&yaw, &dist) >= 0 && dist < 6); s++) game_update(1.0f / 60, feet, eye);
	nearest(&yaw, &dist);
	dump(yaw, 0); // 2: they close in
	float head[3] = {feet[0], feet[1] + eye, feet[2]};
	for (int s = 0; s < 400; s++) { // run on until one of their bullets is in the air
		int clear, c;
		game_update(1.0f / 120, feet, eye);
		c = game_vertices(v, &clear); (void)c;
		if (clear) { for (int q = 0; q < 24; q++) game_update(1.0f / 120, feet, eye); break; }
	}
	nearest(&yaw, &dist);
	{ // 3: incoming fire, seen after stepping out of its way
		float x = feet[0], z = feet[2];
		world_move(feet, cosf(yaw) * 0.7f, -sinf(yaw) * 0.7f);
		nearest(&yaw, &dist);
		dump(yaw + 0.12f, 0);
		feet[0] = x; feet[2] = z;
	}
	game_reset(FOES_PISTOLS);
	for (int s = 0; s < 600 && !(nearest(&yaw, &dist) >= 0 && dist < 4.5f); s++) game_update(1.0f / 60, feet, eye);
	if (nearest(&yaw, &dist) >= 0) {
		float fw[3] = {-sinf(yaw) * cosf(-0.08f), sinf(-0.08f), -cosf(yaw) * cosf(-0.08f)};
		game_shoot(head, fw);
		int before = game_enemies_left();
		for (int s = 0; s < 200 && game_enemies_left() == before; s++) game_update(0.003f, feet, eye);
		for (int s = 0; s < 14; s++) game_update(0.01f, feet, eye);
	}
	dump(yaw, -0.08f); // 4: shatter
	game_reset(FOES_PISTOLS);
	{ // 5: an enemy up close
		float p[3], eyaw, x = feet[0], z = feet[2];
		uint32_t frame;
		for (int s = 0; s < 60; s++) game_update(1.0f / 60, feet, eye);
		for (int i = 0; i < MAX_ENEMIES; i++)
			if (game_enemy(i, &frame, p, &eyaw)) {
				feet[0] = p[0] - sinf(eyaw - 0.35f) * 1.9f; feet[2] = p[2] - cosf(eyaw - 0.35f) * 1.9f;
				dump(atan2f(feet[0] - p[0], feet[2] - p[2]), -0.2f);
				break;
			}
		feet[0] = x; feet[2] = z;
	}
	game_reset(FOES_OFF);
	{ // 6: a bullet crossing the view
		float yw = spawn_yaw, f3[3] = {-sinf(yw), 0, -cosf(yw)}, rt[3] = {cosf(yw), 0, -sinf(yw)};
		float from[3] = {head[0] + f3[0] * 1.6f + rt[0] * 0.9f, head[1] + 0.05f, head[2] + f3[2] * 1.6f + rt[2] * 0.9f};
		float dir[3] = {-rt[0] * 0.95f + f3[0] * 0.3f, 0, -rt[2] * 0.95f + f3[2] * 0.3f};
		game_shoot(from, dir);
		game_update(0.05f, feet, eye);
		dump(yw, 0);
	}
	fclose(out);
	printf("eye %.2f\n", eye);
	return 0;
}
