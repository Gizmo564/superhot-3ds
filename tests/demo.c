// records a clip: a scripted player drives the real simulation, drawn like the 3DS draws it
// demo romfs            -> tries many play styles and prints the best one
// demo romfs out.mp4 N  -> records the arrival close up, a look at the lamps, then play style N
#include "../source/world.c"
#include "../source/sound.c"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
static const PoseVtx *lodPose[4];
static uint32_t lodNv[4];

// a software version of main.c's voices: same mix, same pitch, resampled the same way
#define VOICES 12
#define SECONDS 150
static int16_t *clipData[CLIPS], track[CLIP_RATE * SECONDS][2];
static long clipLen[CLIPS], frameNo, trackLen;
static struct { bool on; int kind, clip; float pos[3], pitch; double at; long age; } voice[VOICES];
static float soundScale;

static void load_sounds(const char *dir) {
	for (int k = 0; k < CLIPS; k++) {
		char path[600];
		snprintf(path, sizeof path, "/tmp/%s.pcm", clip_name[k]); // decoded from the .adp files by dec.py
		FILE *f = fopen(path, "rb");
		if (!f) { printf("missing %s\n", path); exit(1); }
		clipData[k] = malloc(CLIP_RATE * 2 * 8);
		clipLen[k] = fread(clipData[k], 2, CLIP_RATE * 8, f);
		fclose(f);
	}
	(void)dir;
}

static void mix_frame(const float *ear, const float *right, float timeScale, float dt) {
	static long order;
	SoundEvent e[MAX_SOUNDS];
	int n = game_sounds(e);
	float timePitch = sound_time(&soundScale, timeScale, dt);
	for (int k = 0; k < n; k++) {
		int v = 0;
		for (int i = 0; i < VOICES; i++) {
			if (!voice[i].on) { v = i; break; }
			if (voice[i].age < voice[v].age) v = i;
		}
		voice[v].on = true;
		voice[v].kind = e[k].kind;
		voice[v].clip = sound_clip(e[k].kind);
		memcpy(voice[v].pos, e[k].pos, 12);
		voice[v].pitch = sound_pitch(e[k].kind);
		voice[v].at = 0;
		voice[v].age = ++order;
	}
	long from = frameNo * CLIP_RATE / 30, to = (frameNo + 1) * CLIP_RATE / 30;
	for (int i = 0; i < VOICES; i++) {
		if (!voice[i].on) continue;
		float l, r;
		sound_mix(voice[i].kind, voice[i].pos, ear, right, &l, &r);
		double step = voice[i].pitch * (sound_slows(voice[i].kind) ? timePitch : 1);
		for (long t = from; t < to && t < CLIP_RATE * SECONDS; t++, voice[i].at += step) {
			long a = (long)voice[i].at;
			if (a + 1 >= clipLen[voice[i].clip]) { voice[i].on = false; break; }
			float x = clipData[voice[i].clip][a] + (clipData[voice[i].clip][a + 1] - clipData[voice[i].clip][a]) * (voice[i].at - a);
			float out[2] = {track[t][0] + x * l * 0.8f, track[t][1] + x * r * 0.8f};
			for (int c = 0; c < 2; c++) track[t][c] = out[c] > 32767 ? 32767 : out[c] < -32768 ? -32768 : out[c];
		}
	}
	trackLen = to;
}

static float lamps[32][3];
static uint32_t nlamps;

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
	m.hand = block(f, h[3] * 48);
	m.pose = block(f, (size_t)h[3] * h[0] * sizeof(PoseVtx));
	fclose(f);
	lodPose[0] = m.pose; lodNv[0] = m.nv;
	f = openf(argv[1], "lod.bin");
	fseek(f, 8, SEEK_SET);
	if (fread(lodNv + 1, 4, 3, f) != 3) exit(1);
	for (int k = 1; k < 4; k++) lodPose[k] = block(f, (size_t)m.nframes * lodNv[k] * sizeof(PoseVtx));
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
	load_sounds(argv[1]);
	f = openf(argv[1], "lights.bin");
	if (fread(&nlamps, 4, 1, f) != 1 || nlamps > 32 || fread(lamps, 12, nlamps, f) != nlamps) exit(1);
	fclose(f);
}


#ifndef W
#define W 400
#define H 240
#endif
#define DT (1.0f / 30)

typedef struct { float p[3]; uint8_t c[4]; } PV;
typedef struct { PV *v; uint32_t n; } Mesh;
static Mesh level, gates[2], fps;
static float hinge[2][4];
static uint8_t img[H][W][3];
static float depth[H][W];
static float cam[3], cr[3], cu[3], cf[3];
static int glow = 1, bloom = 1; // the two graphics settings
static int back = -1; // plain background colour, for cut-out pictures
static bool first_person = true, bare; // bare: no level, for cut-out pictures

static void append(Mesh *m, FILE *f) { // an indexed chunk, unrolled
	float c[4];
	uint32_t n[2];
	if (fread(c, 4, 4, f) != 4 || fread(n, 4, 2, f) != 2) exit(1);
	PV *v = block(f, n[0] * 16);
	uint16_t *ix = block(f, (n[1] * 2 + 3) & ~3u);
	m->v = realloc(m->v, (m->n + n[1]) * sizeof(PV));
	for (uint32_t i = 0; i < n[1]; i++) m->v[m->n++] = v[ix[i]];
}

static void load_meshes(const char *dir) {
	FILE *f = openf(dir, "level_full.bin");
	uint32_t chunks;
	fseek(f, 4, SEEK_SET);
	if (fread(&chunks, 4, 1, f) != 1) exit(1);
	fseek(f, 24, SEEK_SET);
	while (chunks--) append(&level, f);
	fclose(f);
	f = openf(dir, "doors.bin");
	for (int k = 0; k < 2; k++) { if (fread(hinge[k], 4, 4, f) != 4) exit(1); append(&gates[k], f); }
	fclose(f);
	f = openf(dir, "fpshand.bin");
	if (fread(&fps.n, 4, 1, f) != 1) exit(1);
	fps.v = block(f, fps.n * sizeof(PV));
	fclose(f);
}

typedef struct { float x, y, z, c[4]; } CV; // camera space, z = forward

static void raster(const CV *a, const CV *b, const CV *c, bool cull, bool write) {
	const CV *q[3] = {a, b, c};
	float x[3], y[3], w[3], k = H / 2 / tanf(0.5235988f);
	for (int i = 0; i < 3; i++) { w[i] = 1 / q[i]->z; x[i] = W / 2 + q[i]->x * w[i] * k; y[i] = H / 2 - q[i]->y * w[i] * k; }
	float area = (x[1] - x[0]) * (y[2] - y[0]) - (y[1] - y[0]) * (x[2] - x[0]);
	if (fabsf(area) < 1e-9f || (cull && area > 0)) return;
	int x0 = fmaxf(floorf(fminf(x[0], fminf(x[1], x[2]))), 0), x1 = fminf(ceilf(fmaxf(x[0], fmaxf(x[1], x[2]))), W);
	int y0 = fmaxf(floorf(fminf(y[0], fminf(y[1], y[2]))), 0), y1 = fminf(ceilf(fmaxf(y[0], fmaxf(y[1], y[2]))), H);
	for (int py = y0; py < y1; py++)
		for (int px = x0; px < x1; px++) {
			float X = px + 0.5f, Y = py + 0.5f;
			float l0 = ((x[1] - X) * (y[2] - Y) - (y[1] - Y) * (x[2] - X)) / area;
			float l1 = ((x[2] - X) * (y[0] - Y) - (y[2] - Y) * (x[0] - X)) / area;
			float l2 = 1 - l0 - l1;
			if (l0 < -1e-6f || l1 < -1e-6f || l2 < -1e-6f) continue;
			float iz = l0 * w[0] + l1 * w[1] + l2 * w[2];
			if (iz <= depth[py][px]) continue;
			float col[4];
			for (int j = 0; j < 4; j++) col[j] = (l0 * w[0] * q[0]->c[j] + l1 * w[1] * q[1]->c[j] + l2 * w[2] * q[2]->c[j]) / iz;
			float al = col[3] / 255;
			for (int j = 0; j < 3; j++) img[py][px][j] = col[j] * al + img[py][px][j] * (1 - al) + 0.5f;
			if (write) depth[py][px] = iz;
		}
}

static void triangle(const CV *t, bool cull, bool write) { // clips at the near plane
	CV out[4];
	int n = 0;
	for (int i = 0; i < 3; i++) {
		const CV *a = &t[i], *b = &t[(i + 1) % 3];
		bool in = a->z > 0.1f;
		if (in) out[n++] = *a;
		if (in != (b->z > 0.1f)) {
			float k = (0.1f - a->z) / (b->z - a->z);
			CV m = {a->x + (b->x - a->x) * k, a->y + (b->y - a->y) * k, 0.1f, {0}};
			for (int j = 0; j < 4; j++) m.c[j] = a->c[j] + (b->c[j] - a->c[j]) * k;
			out[n++] = m;
		}
	}
	for (int i = 1; i + 1 < n; i++) raster(&out[0], &out[i], &out[i + 1], cull, write);
}

static CV see(float px, float py, float pz, const uint8_t *c) {
	float d[3] = {px - cam[0], py - cam[1], pz - cam[2]};
	return (CV){d[0] * cr[0] + d[1] * cr[1] + d[2] * cr[2], d[0] * cu[0] + d[1] * cu[1] + d[2] * cu[2],
	            d[0] * cf[0] + d[1] * cf[1] + d[2] * cf[2], {c[0], c[1], c[2], c[3]}};
}

// vertices turned by a about the upright axis through (hx, hz), then moved
static void world_mesh(const PV *v, uint32_t n, float a, float hx, float hz, bool cull, bool write) {
	float s = sinf(a), c = cosf(a);
	for (uint32_t i = 0; i + 2 < n; i += 3) {
		CV t[3];
		for (int k = 0; k < 3; k++) {
			const PV *p = &v[i + k];
			float x = p->p[0] - hx, z = p->p[2] - hz;
			t[k] = see(hx + c * x + s * z, p->p[1], hz - s * x + c * z, p->c);
		}
		triangle(t, cull, write);
	}
}

static Vtx dyn[MAX_DYN_VERTS];

// an arriving enemy, the same sums as shard.v.pica
static void arrival(int i, Pose pose, const float *pos, float yaw) {
	float cs = cosf(yaw), sn = sinf(yaw);
	for (uint32_t n = 0; n < m.nshards; n++) {
		float white, rows[12];
		if (!game_assemble(i, n, &white, rows)) continue;
		Range r = m.shard[n];
		for (uint32_t j = r.start; j + 2 < r.start + r.count; j += 3) {
			CV t[3];
			for (int v = 0; v < 3; v++) {
				PoseVtx q = posed(pose, j + v);
				float l[3] = {q.x * 0.001f, q.y * 0.001f, q.z * 0.001f}, nl[3] = {q.nx / 127.0f, q.ny / 127.0f, q.nz / 127.0f}, o[3], nn[3];
				for (int d = 0; d < 3; d++) {
					o[d] = rows[d * 4] * l[0] + rows[d * 4 + 1] * l[1] + rows[d * 4 + 2] * l[2] + rows[d * 4 + 3];
					nn[d] = rows[d * 4] * nl[0] + rows[d * 4 + 1] * nl[1] + rows[d * 4 + 2] * nl[2];
				}
				float at[3] = {pos[0] + cs * o[0] + sn * o[2], pos[1] + o[1], pos[2] - sn * o[0] + cs * o[2]};
				float nw[3] = {cs * nn[0] + sn * nn[2], nn[1], -sn * nn[0] + cs * nn[2]};
				float vw[3] = {cam[0] - at[0], cam[1] - at[1], cam[2] - at[2]}, vl = sqrtf(dot(vw, vw));
				for (int d = 0; d < 3; d++) vw[d] /= vl;
				uint8_t col[4] = {0, 0, 0, 255};
				crystal(nw, vw, col);
				col[0] += (237 - col[0]) * white; col[1] += (245 - col[1]) * white; col[2] += (255 - col[2]) * white;
				t[v] = see(at[0], at[1], at[2], col);
			}
			triangle(t, false, true);
		}
	}
}

static void render(float kick, float recoil_flash) {
	uint8_t bg[3] = {216, 216, 216};
	if (back >= 0) bg[0] = bg[1] = bg[2] = back;
	if (game_player_hit()) { bg[0] = 176; bg[1] = bg[2] = 32; }
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++) { memcpy(img[y][x], bg, 3); depth[y][x] = 0; }
	if (!bare) world_mesh(level.v, level.n, 0, 0, 0, true, true);
	for (int k = 0; k < 2 && !bare; k++) world_mesh(gates[k].v, gates[k].n, hinge[k][3] * game_doors(), hinge[k][0], hinge[k][2], false, true);
	for (int i = 0; i < MAX_ENEMIES; i++) {
		Pose pose;
		float p[3], yaw, appear;
		if (!game_enemy(i, &pose, p, &yaw, &appear)) continue;
		float dist = sqrtf((p[0] - cam[0]) * (p[0] - cam[0]) + (p[1] + 1 - cam[1]) * (p[1] + 1 - cam[1]) + (p[2] - cam[2]) * (p[2] - cam[2]));
		int lod = dist > 10 ? 3 : dist > 7 ? 2 : dist > 4 ? 1 : 0;
		float cs = cosf(yaw), sn = sinf(yaw);
		const PoseVtx *va = lodPose[lod] + (size_t)pose.a * lodNv[lod], *vb = lodPose[lod] + (size_t)pose.b * lodNv[lod];
		if (appear < 1) { arrival(i, pose, p, yaw); continue; }
		for (uint32_t j = 0; j + 2 < lodNv[lod]; j += 3) {
			CV t[3];
			for (int k = 0; k < 3; k++) {
				const PoseVtx *a = &va[j + k], *b = &vb[j + k];
#define L(f) (a->f + (b->f - a->f) * pose.mix)
				float x = L(x) * 0.001f, y = L(y) * 0.001f, z = L(z) * 0.001f, nx = L(nx) / 127, ny = L(ny) / 127, nz = L(nz) / 127;
				float at[3] = {p[0] + cs * x + sn * z, p[1] + y, p[2] - sn * x + cs * z}, nw[3] = {cs * nx + sn * nz, ny, -sn * nx + cs * nz};
				float vw[3] = {cam[0] - at[0], cam[1] - at[1], cam[2] - at[2]}, len = sqrtf(dot(vw, vw));
				for (int c = 0; c < 3; c++) vw[c] /= len;
				uint8_t col[4] = {0, 0, 0, 255};
				crystal(nw, vw, col);
				t[k] = see(at[0], at[1], at[2], col);
			}
			triangle(t, false, true);
		}
	}
	for (int n = 0; n < MAX_BURSTS; n++) { // the same sums as shard.v.pica
		BurstInfo info;
		if (!game_burst(n, &info)) continue;
		float cs = cosf(info.yaw), sn = sinf(info.yaw);
		for (uint32_t i = 0; i < m.nshards; i++) {
			float fall[4], rows[12];
			if (!game_shard(n, i, fall, rows)) continue;
			Collapse k = {fall[0], fall[1], fall[2], fall[3]};
			Range r = m.shard[i];
			for (uint32_t j = r.start; j + 2 < r.start + r.count; j += 3) {
				CV t[3];
				for (int c = 0; c < 3; c++) {
					PoseVtx q = posed(info.pose, j + c);
					float l[3] = {q.x * 0.001f, q.y * 0.001f, q.z * 0.001f}, col3[3], o[3], nl[3] = {q.nx / 127.0f, q.ny / 127.0f, q.nz / 127.0f}, nn[3];
					collapsed(&bursts[n], &k, l, col3);
					for (int d = 0; d < 3; d++) {
						o[d] = rows[d * 4] * col3[0] + rows[d * 4 + 1] * col3[1] + rows[d * 4 + 2] * col3[2] + rows[d * 4 + 3];
						nn[d] = rows[d * 4] * nl[0] + rows[d * 4 + 1] * nl[1] + rows[d * 4 + 2] * nl[2];
					}
					float at[3] = {info.pos[0] + cs * o[0] + sn * o[2], info.pos[1] + o[1], info.pos[2] - sn * o[0] + cs * o[2]};
					float len = sqrtf(dot(nn, nn)) + 1e-6f, nw[3] = {(cs * nn[0] + sn * nn[2]) / len, nn[1] / len, (-sn * nn[0] + cs * nn[2]) / len};
					float vw[3] = {cam[0] - at[0], cam[1] - at[1], cam[2] - at[2]}, vl = sqrtf(dot(vw, vw));
					for (int d = 0; d < 3; d++) vw[d] /= vl;
					uint8_t col[4] = {0, 0, 0, 255};
					crystal(nw, vw, col);
					float nv = dot(nw, vw);
					if (glow && nv < 0) { col[0] = 255; col[1] = 184 + 64 * -nv; col[2] = 64 + 153 * -nv; }
					t[c] = see(at[0], at[1], at[2], col);
				}
				triangle(t, false, true);
			}
		}
	}
	int clear, n = game_vertices(dyn, cam, &clear);
	if (bloom) { int lit = glow_vertices(dyn + n, cam, (const float(*)[3])lamps, nlamps); n += lit; clear += lit; }
	for (int i = 0; i + 2 < n; i += 3) {
		CV t[3];
		for (int k = 0; k < 3; k++) t[k] = see(dyn[i + k].x, dyn[i + k].y, dyn[i + k].z, &dyn[i + k].r);
		triangle(t, false, i < n - clear);
	}
	if (!first_person) return;
	memset(depth, 0, sizeof depth); // the hand is always in front
	for (uint32_t i = 0; i + 2 < fps.n; i += 3) {
		CV t[3];
		for (int k = 0; k < 3; k++) {
			const PV *p = &fps.v[i + k];
			float a = 0.16f * kick, c = cosf(a), sn = sinf(a), py = -0.36f, pz = -0.5f, y = p->p[1] - py, z = p->p[2] - pz;
			t[k] = (CV){p->p[0], py + c * y - sn * z, -(pz + sn * y + c * z + 0.05f * kick), {p->c[0], p->c[1], p->c[2], 255}};
		}
		triangle(t, false, true);
	}
	for (int s = 2; s < 7; s++)
		for (int o = -1; o < 1; o++) {
			memset(img[H / 2 + o][W / 2 - s], 20, 3); memset(img[H / 2 + o][W / 2 + s - 1], 20, 3);
			memset(img[H / 2 - s][W / 2 + o], 20, 3); memset(img[H / 2 + s - 1][W / 2 + o], 20, 3);
		}
}

#include "../source/words.h"
static void overlay(void) { // as ending_vertices() in main.c
	int word = game_ending();
	float taken = game_taken();
	if (taken >= 0) {
		float k = fminf(1, taken / 0.8f);
		for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) for (int c = 0; c < 3; c++) img[y][x][c] += (255 - img[y][x][c]) * k;
		return;
	}
	if (!word) return;
	for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) for (int c = 0; c < 3; c++) img[y][x][c] = img[y][x][c] * (255 - 110) / 255;
	const WordRect *r = word == 1 ? word_super : word_hot;
	int count = word == 1 ? sizeof word_super / sizeof *r : sizeof word_hot / sizeof *r;
	for (int i = 0; i < count; i++)
		for (int y = r[i].y; y < r[i].y + r[i].h; y++)
			for (int x = r[i].x; x < r[i].x + r[i].w; x++)
				for (int c = 0; c < 3; c++) img[y][x][c] += (255 - img[y][x][c]) * r[i].a / 255;
}

static void put(FILE *video, float timeScale) {
	overlay();
	mix_frame(cam, cr, timeScale, DT);
	fwrite(img, 1, sizeof img, video);
	frameNo++;
}

static float wrap(float a) { while (a > 3.14159265f) a -= 6.2831853f; while (a < -3.14159265f) a += 6.2831853f; return a; }

// plays one game; returns kills, and records it if video is not NULL
static int play(int style, float start_yaw, FILE *video, int *frames, bool *hit) {
	float turn = 1.6f + 0.4f * (style % 4), side_walk = 0.25f + 0.15f * ((style / 4) % 4);
	float period = 1.0f + 0.5f * ((style / 16) % 5), advance = 0.15f * ((style / 80) % 3);
	float pos[3] = {feet[0], feet[1], feet[2]}, vy = 0, yaw = start_yaw, pitch = 0;
	float timeScale = 0.03f, burst = 0, cooldown = 0.5f, kick = 0, t = 0, after = 0;
	int n;
	game_reset(FOES_PISTOLS);
	world_set_doors(false);
	bool stopgo = getenv("STOPGO") != NULL;
	immortal = stopgo;
	for (n = 0; n < 30 * 75; n++, t += DT) {
		float head[3] = {pos[0], pos[1] + eye, pos[2]}, best = 1e9f, want = yaw, lift = 0;
		bool visible = false;
		for (int i = 0; i < MAX_ENEMIES; i++) {
			Pose fr;
			float p[3], ey, ap;
			if (!game_enemy(i, &fr, p, &ey, &ap)) continue;
			float d[3] = {p[0] - head[0], p[1] + 1.15f - head[1], p[2] - head[2]}, len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
			float u[3] = {d[0] / len, d[1] / len, d[2] / len};
			bool sees = world_ray(head, u, len, 0) >= len - 0.15f;
			float score = len + (sees ? 0 : 100);
			if (score < best) { best = score; visible = sees; want = atan2f(-d[0], -d[2]); lift = asinf(u[1]); }
		}
		float err = wrap(want - yaw), step = fmaxf(-turn * DT, fminf(turn * DT, err * 7 * DT));
		float dp = (lift - pitch) * fminf(1, 6 * DT);
		bool still = stopgo && fmodf(t, 6) >= 3; // STOPGO=1: 3 s moving, 3 s frozen, and you cannot be hurt
		if (still) step = dp = 0;
		yaw += step; pitch += dp;
		float walked = 0;
		if (!game_player_hit()) {
			float side = (fmodf(t, 2 * period) < period ? 1 : -1) * side_walk, fwd = best > 5 ? advance : best < 2.5f ? -advance : 0;
			if (still || !game_enemies_left()) side = fwd = 0;
			if (stopgo && !still) side = (fmodf(t, 1.5f) < 0.75f ? 1 : -1) * 0.6f;
			float sy = sinf(yaw), cy = cosf(yaw), ox = pos[0], oz = pos[2];
			world_move(pos, (-sy * fwd + cy * side) * 4 * DT, (-cy * fwd - sy * side) * 4 * DT);
			world_fall(pos, &vy, DT);
			walked = hypotf(pos[0] - ox, pos[2] - oz) / DT;
		}
		cooldown -= DT;
		kick = fmaxf(0, kick - DT * 6);
		float cp = cosf(pitch), sp = sinf(pitch), sy = sinf(yaw), cy = cosf(yaw);
		if (visible && !game_player_hit() && cooldown <= 0 && !still && fabsf(wrap(want - yaw)) < 0.025f) {
			float fw[3] = {-sy * cp, sp, -cy * cp};
			head[0] = pos[0]; head[1] = pos[1] + eye; head[2] = pos[2];
			game_shoot(head, fw);
			cooldown = 0.7f; kick = 1; burst = 0.15f;
		}
		float target = time_scale_target(walked, fabsf(step) / DT * 57.3f);
		timeScale += (target - timeScale) * fminf(1, DT * 12);
		if (burst > 0) { burst -= DT; timeScale = 1; }
		float look_dir[3] = {-sy, 0, -cy};
		game_update(DT * timeScale, DT, pos, eye, look_dir);
		if (video) {
			cam[0] = pos[0]; cam[1] = pos[1] + eye; cam[2] = pos[2];
			cr[0] = cy; cr[1] = 0; cr[2] = -sy;
			cu[0] = sy * sp; cu[1] = cp; cu[2] = cy * sp;
			cf[0] = -sy * cp; cf[1] = sp; cf[2] = -cy * cp;
			render(kick, 0);
			put(video, timeScale);
		}
		if (game_player_hit() || !game_enemies_left()) { if ((after += DT) > 2) break; }
	}
	*frames = n;
	*hit = game_player_hit();
	return 8 - game_enemies_left();
}

static void look(const float *from, const float *to) {
	float d[3] = {to[0] - from[0], to[1] - from[1], to[2] - from[2]}, len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
	float yaw = atan2f(-d[0], -d[2]), pitch = asinf(d[1] / len);
	float sy = sinf(yaw), cy = cosf(yaw), sp = sinf(pitch), cp = cosf(pitch);
	memcpy(cam, from, 12);
	cr[0] = cy; cr[1] = 0; cr[2] = -sy;
	cu[0] = sy * sp; cu[1] = cp; cu[2] = cy * sp;
	cf[0] = -sy * cp; cf[1] = sp; cf[2] = -cy * cp;
}

// the arrival close up at full and then quarter speed, then a walk-round look at the lamps
static void showcase(FILE *video) {
	first_person = false;
	float ahead[3] = {0, 0, 1}, away[3] = {feet[0], feet[1] - 50, feet[2]}, p[3], yaw, appear;
	Pose pose;
	for (int pass = 0; pass < 2; pass++) {
		game_reset(FOES_PISTOLS);
		game_stress();
		for (int i = 0; i < MAX_ENEMIES; i++) if (i != 4) enemy[i].present = false;
		if (!game_enemy(4, &pose, p, &yaw, &appear)) exit(1);
		float from[3] = {p[0] - sinf(yaw) * 2.4f, p[1] + 1.35f, p[2] - cosf(yaw) * 2.4f}, to[3] = {p[0], p[1] + 0.95f, p[2]};
		look(from, to);
		SoundEvent drop[MAX_SOUNDS];
		game_sounds(drop);
		for (int i = 0; i < (pass ? 150 : 60); i++) {
			if (i == 10) emit(SND_SPAWN, p);
			if (i >= 10) game_update(0, DT * (pass ? 0.25f : 1), away, eye, ahead);
			render(0, 0);
			put(video, 1);
		}
	}
	first_person = true;
	game_reset(FOES_OFF);
	float base = 0; // a side of the first lamp with a clear view of it
	for (int n = 0; n < 16; n++) {
		float from[3] = {lamps[0][0] + cosf(n * 0.3927f) * 2.2f, lamps[0][1] + 0.35f, lamps[0][2] + sinf(n * 0.3927f) * 2.2f};
		float d[3] = {lamps[0][0] - from[0], lamps[0][1] - from[1], lamps[0][2] - from[2]}, len = sqrtf(dot(d, d)), below;
		for (int k = 0; k < 3; k++) d[k] /= len;
		float under[3] = {from[0], from[1] - 1, from[2]};
		if (world_ray(from, d, len - 0.4f, 0) >= len - 0.4f && world_ground(under, &below)) { base = n * 0.3927f; break; }
	}
	for (int i = 0; i < 150; i++) { // a slow look around it
		float a = base + (i - 75) * 0.003f, from[3] = {lamps[0][0] + cosf(a) * 2.2f, lamps[0][1] + 0.35f, lamps[0][2] + sinf(a) * 2.2f};
		float to[3] = {lamps[0][0], lamps[0][1] - 0.15f, lamps[0][2]};
		look(from, to);
		render(0, 0);
		put(video, 1);
	}
}

// an enemy turning to follow someone walking round him, then the end of a level
static void ending_show(FILE *video) {
	float ahead[3] = {0, 0, 1}, p[3], yaw, appear;
	Pose pose;
	SoundEvent drop[MAX_SOUNDS];
	game_reset(FOES_PISTOLS);
	for (int i = 1; i < MAX_ENEMIES; i++) enemy[i].present = false;
	game_enemy(0, &pose, p, &yaw, &appear);
	immortal = true;
	first_person = false;
	float a0 = yaw + 3.14159265f, from[3] = {p[0] - sinf(yaw) * 2.6f, p[1] + 1.3f, p[2] - cosf(yaw) * 2.6f}, to[3] = {p[0], p[1] + 0.8f, p[2]};
	for (int n = 0; n < 240; n++) {
		float a = a0 + (n < 30 ? 0 : (n - 30) * 0.022f), you[3] = {p[0] + 3 * sinf(a), p[1], p[2] + 3 * cosf(a)};
		game_update(DT * 0.6f, DT, you, eye, ahead);
		game_enemy(0, &pose, p, &yaw, &appear);
		look(from, to);
		render(0, 0);
		put(video, 0.6f);
	}
	first_person = true;
	game_reset(FOES_PISTOLS);
	game_stress();
	float away[3] = {feet[0], feet[1] - 50, feet[2]};
	for (int n = 0; n < 60; n++) game_update(0, DT, away, eye, ahead);
	game_enemy(0, &pose, p, &yaw, &appear);
	float q[3] = {p[0], p[1], p[2]};
	for (int i = 1; i < 8; i++) game_break(i, q);
	for (int n = 0; n < 200; n++) game_update(DT, DT, away, eye, ahead); // let those pieces go
	game_sounds(drop);
	game_enemy(0, &pose, p, &yaw, &appear); // he walked on while those settled
	memcpy(q, p, sizeof q);
	float you[3] = {q[0] - sinf(yaw) * 3.5f, q[1], q[2] - cosf(yaw) * 3.5f};
	for (int k = 0; k < 16 && world_ray((float[3]){q[0], q[1] + 1.2f, q[2]}, (float[3]){(you[0] - q[0]) / 3.5f, 0, (you[2] - q[2]) / 3.5f}, 3.5f, 0) < 3.5f; k++)
		you[0] = q[0] + 3.5f * sinf(k * 0.3927f), you[2] = q[2] + 3.5f * cosf(k * 0.3927f);
	for (int n = 0; n < 250; n++) {
		if (n == 30) game_break(0, you);
		float dx = q[0] - you[0], dz = q[2] - you[2], d = hypotf(dx, dz);
		if (n > 170 && d > 1.2f && game_taken() < 0) you[0] += dx / d * 2.5f * DT, you[2] += dz / d * 2.5f * DT;
		float fw[3] = {dx / d, 0, dz / d}, head[3] = {you[0], you[1] + eye, you[2]}, at[3] = {q[0], q[1] + 1.1f, q[2]};
		if (n > 170 && d <= 1.25f) game_grab(you, fw);
		game_update(n < 100 ? DT * 0.5f : DT * 0.03f, DT, you, eye, fw);
		look(head, at);
		render(0, 0);
		put(video, 1);
	}
}

static void finish(const char *silent, const char *out) { // writes the sound and joins it to the picture
	FILE *f = fopen("/tmp/demo.s16", "wb");
	fwrite(track, 4, trackLen, f);
	fclose(f);
	char cmd[4000];
	snprintf(cmd, sizeof cmd, "ffmpeg -v error -y -i %s -f s16le -ar %d -ac 2 -i /tmp/demo.s16 -c:v copy -c:a aac -b:a 160k -shortest -movflags +faststart %s", silent, CLIP_RATE, out);
	if (system(cmd)) exit(1);
}

int main(int argc, char **argv) {
	load(argv);
	float start_yaw;
	FILE *f = openf(argv[1], "level_full.bin");
	fseek(f, 20, SEEK_SET);
	if (fread(&start_yaw, 4, 1, f) != 1) return 1;
	fclose(f);
	int frames;
	bool hit;
	if (argc < 4) {
		int best = -1, score = -1000000;
		for (int style = 0; style < 240; style++) {
			int kills = play(style, start_yaw, NULL, &frames, &hit);
			int s = kills * 10000 + (hit ? 0 : 5000) - frames;
			if (s > score) { score = s; best = style; printf("style %d: %d kills, %s, %.1f s\n", style, kills, hit ? "hit" : "survived", frames * DT); }
		}
		printf("best %d\n", best);
		return 0;
	}
	load_meshes(argv[1]);
	char cmd[4000];
	snprintf(cmd, sizeof cmd, "ffmpeg -v error -y -f rawvideo -pix_fmt rgb24 -s 400x240 -r 30 -i - -vf scale=1200:720:flags=neighbor "
	         "-c:v libx264 -crf 23 -pix_fmt yuv420p /tmp/silent.mp4");
	FILE *video = popen(cmd, "w");
	int kills = 0;
	if (!strcmp(argv[3], "ending")) ending_show(video);
	else {
		showcase(video);
		kills = play(atoi(argv[3]), start_yaw, video, &frames, &hit);
	}
	pclose(video);
	finish("/tmp/silent.mp4", argv[2]);
	printf("%d kills, %s, %.1f s\n", kills, hit ? "hit" : "survived", frames * DT);
	return 0;
}
