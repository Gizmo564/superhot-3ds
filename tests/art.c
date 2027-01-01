// high-resolution cut-outs of the game's models for making an icon and banner
//   art romfs outdir      then  python3 tests/art.py outdir
#define W 2048
#define H 2048
#define main demo_main
#include "demo.c"
#undef main

static const char *dir;
static void shot(const char *name) { // drawn on black and on white, so art.py can work out what is see-through
	for (int k = 0; k < 2; k++) {
		back = k * 255;
		render(0, 0);
		char path[600];
		snprintf(path, sizeof path, "%s/%s.%d.rgb", dir, name, k);
		FILE *f = fopen(path, "wb");
		fwrite(img, 1, sizeof img, f);
		fclose(f);
	}
}

static void loose(const char *name, const PV *v, uint32_t n, float turn, float tilt) { // one mesh, framed to fill the picture
	float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f}, mid[3], r = 0;
	for (uint32_t i = 0; i < n; i++)
		for (int k = 0; k < 3; k++) { lo[k] = fminf(lo[k], v[i].p[k]); hi[k] = fmaxf(hi[k], v[i].p[k]); }
	for (int k = 0; k < 3; k++) { mid[k] = (lo[k] + hi[k]) / 2; r = fmaxf(r, (hi[k] - lo[k]) / 2); }
	float d = r * 2.4f, from[3] = {mid[0] + d * sinf(turn) * cosf(tilt), mid[1] + d * sinf(tilt), mid[2] + d * cosf(turn) * cosf(tilt)};
	look(from, mid);
	for (int k = 0; k < 2; k++) {
		for (int y = 0; y < H; y++)
			for (int x = 0; x < W; x++) { memset(img[y][x], k * 255, 3); depth[y][x] = 0; }
		world_mesh(v, n, 0, 0, 0, false, true);
		char path[600];
		snprintf(path, sizeof path, "%s/%s.%d.rgb", dir, name, k);
		FILE *f = fopen(path, "wb");
		fwrite(img, 1, sizeof img, f);
		fclose(f);
	}
}

int main(int argc, char **argv) {
	dir = argv[2];
	load(argv);
	load_meshes(argv[1]);
	first_person = false;
	float ahead[3] = {0, 0, 1}, away[3] = {feet[0], feet[1] - 50, feet[2]}, p[3], yaw, appear;
	Pose pose;

	// the level from the start, with the first enemies in it
	game_reset(FOES_PISTOLS);
	float head[3] = {feet[0], feet[1] + eye, feet[2]}, to[3] = {0, 0, 0};
	for (int i = 0; i < 4; i++) { to[0] += sp[i].x / 4; to[2] += sp[i].z / 4; }
	to[1] = feet[1] + 1;
	look(head, to);
	shot("level");

	game_reset(FOES_PISTOLS);
	game_stress();
	game_update(0, DT, away, eye, ahead);
	for (int i = 0; i < MAX_ENEMIES; i++) if (i != 4) enemy[i].present = false;
	enemy[4].appear = 1;
	if (!game_enemy(4, &pose, p, &yaw, &appear)) return 1;
	bare = true;
	float turn[3] = {0, 0.6f, 1.57f};
	const char *view[3] = {"front", "angle", "side"};
	for (int c = 0; c < 6; c++) // one frame from each animation
		for (int v = 0; v < 3; v++) {
			enemy[4].from = m.clip[c].first + m.clip[c].n / 2;
			enemy[4].blend = 0;
			float a = yaw + turn[v], from[3] = {p[0] - sinf(a) * 2.1f, p[1] + 1.15f, p[2] - cosf(a) * 2.1f}, mid[3] = {p[0], p[1] + 0.95f, p[2]};
			look(from, mid);
			char name[40];
			snprintf(name, sizeof name, "enemy-pose%d-%s", c + 1, view[v]);
			shot(name);
		}

	// the same enemy breaking, at three moments
	enemy[4].from = m.clip[0].first;
	float a = yaw + 0.6f, from[3] = {p[0] - sinf(a) * 2.9f, p[1] + 1.3f, p[2] - cosf(a) * 2.9f}, mid[3] = {p[0], p[1] + 0.9f, p[2]};
	look(from, mid);
	game_break(4, from);
	for (int k = 1, done = 0; k <= 3; k++) {
		for (; done < k * 5; done++) game_update(DT * 0.7f, DT, away, eye, ahead);
		char name[40];
		snprintf(name, sizeof name, "shatter-%d", k);
		shot(name);
	}

	// one bullet with its trail, from the side
	game_reset(FOES_PISTOLS);
	game_update(0, DT, away, eye, ahead);
	for (int i = 0; i < MAX_ENEMIES; i++) enemy[i].present = false;
	float at[3] = {p[0], p[1] + 1.2f, p[2]};
	bullet[0] = (Bullet){.live = true, .p = {at[0], at[1], at[2]}, .v = {8, 0, 0}, .from = {at[0] - 3, at[1], at[2]}};
	float side[3] = {at[0] - 0.5f, at[1] + 0.25f, at[2] + 1.1f}, tail[3] = {at[0] - 0.5f, at[1], at[2]};
	look(side, tail);
	shot("bullet");

	loose("pistol-side", (const PV *)m.gun, m.gun_nv, 1.57f, 1.45f);
	loose("pistol-top", (const PV *)m.gun, m.gun_nv, 1.57f, 0);
	loose("pistol-angle", (const PV *)m.gun, m.gun_nv, 2.3f, 0.3f);
	loose("hand-and-pistol", fps.v, fps.n, -0.9f, 0.25f);
	loose("hand-from-behind", fps.v, fps.n, -0.25f, 0.2f);
	return 0;
}
