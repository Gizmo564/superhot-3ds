// What can be seen from where, worked out ahead so the 3DS need not draw what is behind walls.
// cc -O2 -ffast-math tools/vis.c -lm -o /tmp/vis && /tmp/vis romfs/levels/NN   (after every tool that edits the level)
// vis.bin: "VIS1", u32 pieces in level_full, in level_ao, cells; then cells sorted by key:
//          u32 key, 4 x u32 mask (level_full), 4 x u32 mask (level_ao)
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CELL 3.0f
#define RES 256
#define MARGIN 1.2f // pixels across one face of the cube of sight
typedef struct { float v[3][3], n[3]; int piece; } Tri;
typedef struct { Tri *t; int nt, pieces; float (*ball)[4]; int *first; } Level;

static void die(const char *s) { fprintf(stderr, "%s\n", s); exit(1); }
static float dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void sub(float *o, const float *a, const float *b) { for (int k = 0; k < 3; k++) o[k] = a[k] - b[k]; }
static void cross(float *o, const float *a, const float *b) {
	o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
}

static Level load(const char *dir, const char *name) {
	char path[512];
	snprintf(path, sizeof path, "%s/%s", dir, name);
	FILE *f = fopen(path, "rb");
	if (!f) die("level missing");
	uint32_t head[6];
	if (fread(head, 4, 6, f) != 6) die("short level");
	Level l = {.pieces = head[1]};
	if (l.pieces > 128) die("too many pieces");
	l.ball = malloc(l.pieces * sizeof *l.ball);
	l.first = malloc((l.pieces + 1) * sizeof *l.first);
	for (int c = 0; c < l.pieces; c++) {
		uint32_t n[2];
		if (fread(l.ball[c], 4, 4, f) != 4 || fread(n, 4, 2, f) != 2) die("short piece");
		float *v = malloc(n[0] * 16);
		uint16_t *i = malloc((n[1] * 2 + 3) & ~3u);
		if (fread(v, 16, n[0], f) != n[0] || fread(i, 1, (n[1] * 2 + 3) & ~3u, f) != ((n[1] * 2 + 3) & ~3u)) die("short piece");
		l.first[c] = l.nt;
		l.t = realloc(l.t, (l.nt + n[1] / 3) * sizeof *l.t);
		for (uint32_t k = 0; k + 2 < n[1]; k += 3) {
			if (i[k] == i[k + 1] || i[k] == i[k + 2]) continue; // taken out by a later tool
			Tri *t = &l.t[l.nt++];
			for (int q = 0; q < 3; q++) memcpy(t->v[q], v + 4 * i[k + q], 12);
			float a[3], b[3];
			sub(a, t->v[1], t->v[0]); sub(b, t->v[2], t->v[0]); cross(t->n, a, b);
			float len = sqrtf(dot(t->n, t->n)) + 1e-12f;
			for (int q = 0; q < 3; q++) t->n[q] /= len;
			t->piece = c;
		}
		free(v); free(i);
	}
	l.first[l.pieces] = l.nt;
	fclose(f);
	return l;
}

// ---- the picture: which triangle owns each pixel ----
static float zbuf[RES * RES];
static int own[RES * RES];
static const float FACE[6][3][3] = { // forward, right, up
	{{1, 0, 0}, {0, 0, 1}, {0, 1, 0}}, {{-1, 0, 0}, {0, 0, -1}, {0, 1, 0}}, {{0, 0, 1}, {-1, 0, 0}, {0, 1, 0}},
	{{0, 0, -1}, {1, 0, 0}, {0, 1, 0}}, {{0, 1, 0}, {1, 0, 0}, {0, 0, 1}}, {{0, -1, 0}, {1, 0, 0}, {0, 0, -1}}};

static void raster(float p[3][3], int id) { // corners in view space, all in front; depth is 1 / z
	float x[3], y[3], w[3];
	for (int k = 0; k < 3; k++) {
		w[k] = 1 / p[k][2];
		x[k] = RES / 2 * (1 + p[k][0] * w[k]);
		y[k] = RES / 2 * (1 - p[k][1] * w[k]);
	}
	float den = (y[1] - y[2]) * (x[0] - x[2]) + (x[2] - x[1]) * (y[0] - y[2]);
	if (fabsf(den) < 1e-7f) return;
	int x0 = fmaxf(0, fminf(x[0], fminf(x[1], x[2]))), x1 = fminf(RES - 1, fmaxf(x[0], fmaxf(x[1], x[2])));
	int y0 = fmaxf(0, fminf(y[0], fminf(y[1], y[2]))), y1 = fminf(RES - 1, fmaxf(y[0], fmaxf(y[1], y[2])));
	float ax = (y[1] - y[2]) / den, ay = (x[2] - x[1]) / den, bx = (y[2] - y[0]) / den, by = (x[0] - x[2]) / den;
	for (int py = y0; py <= y1; py++) {
		float dy = py + 0.5f - y[2], dx = x0 + 0.5f - x[2], a = ax * dx + ay * dy, b = bx * dx + by * dy;
		for (int px = x0; px <= x1; px++, a += ax, b += bx) {
			float c = 1 - a - b;
			if (a < -1e-4f || b < -1e-4f || c < -1e-4f) continue;
			float d = a * w[0] + b * w[1] + c * w[2];
			if (d > zbuf[py * RES + px]) zbuf[py * RES + px] = d, own[py * RES + px] = id;
		}
	}
}

// marks in seen[] every triangle with a pixel, looking all round from eye; as the game, one side only
static long pixels, missed;
static void look(const Level *l, const float *eye, uint8_t *seen, const uint32_t *mask) {
	for (int f = 0; f < 6; f++) {
		const float *fw = FACE[f][0], *rt = FACE[f][1], *up = FACE[f][2];
		memset(zbuf, 0, sizeof zbuf);
		memset(own, -1, sizeof own);
		for (int c = 0; c < l->pieces; c++) {
			float d[3], r = l->ball[c][3] * 1.5f;
			sub(d, l->ball[c], eye);
			float z = dot(d, fw), x = dot(d, rt), y = dot(d, up);
			if (z < -r || fabsf(x) > z + r || fabsf(y) > z + r) continue;
			for (int i = l->first[c]; i < l->first[c + 1]; i++) {
				const Tri *t = &l->t[i];
				float to[3];
				sub(to, eye, t->v[0]);
				if (dot(to, t->n) <= 0) continue; // its back: the game does not draw it
				float v[3][3], cut[4][3];
				for (int k = 0; k < 3; k++) {
					sub(to, t->v[k], eye);
					v[k][0] = dot(to, rt); v[k][1] = dot(to, up); v[k][2] = dot(to, fw);
				}
				int n = 0;
				for (int k = 0; k < 3; k++) { // clip at the near plane
					const float *a = v[k], *b = v[(k + 1) % 3];
					if (a[2] >= 0.05f) memcpy(cut[n++], a, 12);
					if ((a[2] >= 0.05f) != (b[2] >= 0.05f)) {
						float s = (0.05f - a[2]) / (b[2] - a[2]);
						for (int q = 0; q < 3; q++) cut[n][q] = a[q] + (b[q] - a[q]) * s;
						n++;
					}
				}
				for (int k = 2; k < n; k++) {
					float p[3][3];
					memcpy(p[0], cut[0], 12); memcpy(p[1], cut[k - 1], 12); memcpy(p[2], cut[k], 12);
					raster(p, i);
				}
			}
		}
		for (int i = 0; i < RES * RES; i++) {
			if (own[i] < 0) continue;
			if (!mask) { seen[own[i]] = 1; continue; }
			int c = l->t[own[i]].piece;
			pixels++;
			missed += !(mask[c / 32] >> (c % 32) & 1);
		}
	}
}

// ---- where an eye can be ----
static int blocked(const Level *l, const float *from, const float *to) {
	float d[3];
	sub(d, to, from);
	for (int i = 0; i < l->nt; i++) {
		const Tri *t = &l->t[i];
		int out = 0;
		for (int k = 0; k < 3 && !out; k++) {
			float a = t->v[0][k], b = t->v[1][k], c = t->v[2][k];
			out = fminf(a, fminf(b, c)) > fmaxf(from[k], to[k]) || fmaxf(a, fmaxf(b, c)) < fminf(from[k], to[k]);
		}
		if (out) continue;
		float e1[3], e2[3], p[3], s[3], q[3];
		sub(e1, t->v[1], t->v[0]); sub(e2, t->v[2], t->v[0]); cross(p, d, e2);
		float det = dot(e1, p);
		if (fabsf(det) < 1e-9f) continue;
		sub(s, from, t->v[0]);
		float u = dot(s, p) / det;
		if (u < 0 || u > 1) continue;
		cross(q, s, e1);
		float v = dot(d, q) / det, w = dot(e2, q) / det;
		if (v >= 0 && u + v <= 1 && w > 0 && w < 1) return 1;
	}
	return 0;
}

typedef struct { uint32_t key; float p[3]; } Spot;
static Spot *spot;
static int nspot, cap;
static const float HEIGHT[5] = {0.9f, 1.4f, 1.9f, 2.5f, 3.2f}; // ducking a fall, standing, and through a jump

static uint32_t key_of(const float *p) {
	return (uint32_t)((int)floorf(p[0] / CELL) + 512) << 20 | (uint32_t)((int)floorf(p[1] / CELL) + 512) << 10 |
	       (uint32_t)((int)floorf(p[2] / CELL) + 512);
}
static void add_spot(float x, float y, float z) {
	if (nspot == cap) spot = realloc(spot, (cap = cap * 2 + 1024) * sizeof *spot);
	spot[nspot] = (Spot){0, {x, y, z}};
	spot[nspot].key = key_of(spot[nspot].p);
	nspot++;
}
static int by_key(const void *a, const void *b) {
	uint32_t x = ((const Spot *)a)->key, y = ((const Spot *)b)->key;
	return x < y ? -1 : x > y;
}

// points 1.5 m apart over the walkable floor joined to where you start, and beside its edges where no wall is in the way
// where the level's things are (level.txt): the part of the walkable floor you play on; elsewhere all is drawn
static void play_box(const char *dir, const float *start, float *lo, float *hi) {
	for (int k = 0; k < 3; k++) lo[k] = hi[k] = start[k];
	char path[512], line[300], word[32];
	snprintf(path, sizeof path, "%s/level.txt", dir);
	FILE *f = fopen(path, "r");
	while (f && fgets(line, sizeof line, f)) {
		float p[3];
		int group;
		if (sscanf(line, "%31s", word) != 1) continue;
		if (!strcmp(word, "enemy") ? sscanf(line, "%*s %d %*s %f %f %f", &group, p, p + 1, p + 2) != 4 :
		    !strcmp(word, "item") ? sscanf(line, "%*s %*s %f %f %f", p, p + 1, p + 2) != 3 :
		    !strcmp(word, "camp") ? sscanf(line, "%*s %f %f %f", p, p + 1, p + 2) != 3 : 1) continue;
		for (int k = 0; k < 3; k++) lo[k] = fminf(lo[k], p[k]), hi[k] = fmaxf(hi[k], p[k]);
	}
	if (f) fclose(f);
}

static void floor_spots(const Level *l, const char *dir, const float *start) {
	char path[512];
	snprintf(path, sizeof path, "%s/nav.bin", dir);
	FILE *f = fopen(path, "rb");
	uint32_t n;
	if (!f || fread(&n, 4, 1, f) != 1 || n > 20000) die("nav.bin missing or too big");
	static float poly[20000][8][3];
	static int corners[20000];
	for (uint32_t k = 0; k < n; k++) {
		uint32_t h[2];
		if (fread(h, 4, 2, f) != 2 || h[0] > 8 || fread(poly[k], 12, h[0], f) != h[0]) die("bad nav.bin");
		corners[k] = h[0];
		fseek(f, h[1] * 20L, SEEK_CUR);
	}
	fclose(f);
	float lo[3], hi[3];
	play_box(dir, start, lo, hi);
	float (*at)[3] = NULL;
	int na = 0;
	for (uint32_t k = 0; k < n; k++) {
		for (int t = 2; t < corners[k]; t++) {
			const float *a = poly[k][0], *b = poly[k][t - 1], *d = poly[k][t];
			float len = fmaxf(hypotf(b[0] - a[0], b[2] - a[2]), hypotf(d[0] - a[0], d[2] - a[2]));
			int steps = (int)ceilf(len / 1.0f) + 1;
			for (int i = 0; i <= steps; i++)
				for (int j = 0; i + j <= steps; j++) {
					float u = (float)i / steps, v = (float)j / steps, p[3];
					for (int q = 0; q < 3; q++) p[q] = a[q] + (b[q] - a[q]) * u + (d[q] - a[q]) * v;
					int near = 0;
					for (int m = 0; m < na && !near; m++)
						near = fabsf(at[m][0] - p[0]) < 0.75f && fabsf(at[m][2] - p[2]) < 0.75f && fabsf(at[m][1] - p[1]) < 0.8f;
					for (int q = 0; q < 3 && !near; q++) near = p[q] < lo[q] - 6 || p[q] > hi[q] + 6;
					if (near) continue;
					at = realloc(at, (na + 1) * sizeof *at);
					memcpy(at[na++], p, 12);
				}
		}
	}
	for (int m = 0; m < na; m++)
		for (int h = 0; h < 5; h++) {
			float p[3] = {at[m][0], at[m][1] + HEIGHT[h], at[m][2]};
			add_spot(p[0], p[1], p[2]);
			for (int side = 0; side < 4; side++) { // the floor stops half a metre short of walls: look from there too
				float q[3] = {p[0] + (side < 2 ? (side ? -0.6f : 0.6f) : 0), p[1], p[2] + (side >= 2 ? (side == 2 ? 0.6f : -0.6f) : 0)};
				// only where it reaches into a cell the point itself is not in
				if (key_of(q) != key_of(p) && !blocked(l, p, q)) add_spot(q[0], q[1], q[2]);
			}
		}
}

// the triangle of level_full that a finer one was cut from
static int parent(const Level *full, const Tri *t, int **grid, int *count, const float *lo, const int *size) {
	float m[3];
	for (int k = 0; k < 3; k++) m[k] = (t->v[0][k] + t->v[1][k] + t->v[2][k]) / 3;
	int c[3];
	for (int k = 0; k < 3; k++) {
		c[k] = (m[k] - lo[k]) / 4;
		c[k] = c[k] < 0 ? 0 : c[k] >= size[k] ? size[k] - 1 : c[k];
	}
	int g = (c[2] * size[1] + c[1]) * size[0] + c[0], best = -1;
	float err = 0.05f;
	for (int i = 0; i < count[g]; i++) {
		const Tri *p = &full->t[grid[g][i]];
		if (dot(p->n, t->n) < 0.9f) continue;
		float d[3];
		sub(d, m, p->v[0]);
		float off = fabsf(dot(d, p->n));
		for (int k = 0; k < 3; k++) { // how far outside each edge
			float e[3], in[3], from[3];
			sub(e, p->v[(k + 1) % 3], p->v[k]);
			cross(in, p->n, e);
			sub(from, m, p->v[k]);
			float s = dot(from, in) / (sqrtf(dot(in, in)) + 1e-12f);
			if (s < 0) off -= s;
		}
		if (off < err) err = off, best = grid[g][i];
	}
	return best;
}

int main(int argc, char **argv) {
	char path0[512];
	if (argc < 2) die("usage: vis romfs/levels/NN");
	Level full = load(argv[1], "level_full.bin"), ao = load(argv[1], "level_ao.bin");

	float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
	for (int i = 0; i < full.nt; i++)
		for (int q = 0; q < 3; q++)
			for (int k = 0; k < 3; k++) lo[k] = fminf(lo[k], full.t[i].v[q][k]), hi[k] = fmaxf(hi[k], full.t[i].v[q][k]);
	int size[3];
	for (int k = 0; k < 3; k++) size[k] = (int)((hi[k] - lo[k]) / 4) + 1;
	int cells = size[0] * size[1] * size[2];
	int **grid = calloc(cells, sizeof *grid), *count = calloc(cells, sizeof *count);
	for (int i = 0; i < full.nt; i++) {
		int a[3], b[3];
		for (int k = 0; k < 3; k++) {
			float mn = fminf(full.t[i].v[0][k], fminf(full.t[i].v[1][k], full.t[i].v[2][k]));
			float mx = fmaxf(full.t[i].v[0][k], fmaxf(full.t[i].v[1][k], full.t[i].v[2][k]));
			a[k] = (mn - lo[k]) / 4; b[k] = (mx - lo[k]) / 4;
		}
		for (int z = a[2]; z <= b[2]; z++)
			for (int y = a[1]; y <= b[1]; y++)
				for (int x = a[0]; x <= b[0]; x++) {
					int g = (z * size[1] + y) * size[0] + x;
					if (!(count[g] & (count[g] - 1))) grid[g] = realloc(grid[g], (count[g] ? 2 * count[g] : 1) * sizeof(int));
					grid[g][count[g]++] = i;
				}
	}
	// for each coarse triangle, the finer pieces it went into
	uint32_t (*into)[4] = calloc(full.nt, sizeof *into), orphans[4] = {0};
	int lost = 0;
	for (int i = 0; i < ao.nt; i++) {
		int p = parent(&full, &ao.t[i], grid, count, lo, size), c = ao.t[i].piece;
		if (p >= 0) into[p][c / 32] |= 1u << (c % 32);
		else orphans[c / 32] |= 1u << (c % 32), lost++; // not found: always drawn
	}

	float start[3];
	FILE *head_of = fopen((snprintf(path0, sizeof path0, "%s/level_full.bin", argv[1]), path0), "rb");
	if (!head_of || fseek(head_of, 8, SEEK_SET) || fread(start, 4, 3, head_of) != 3) die("no start");
	fclose(head_of);
	floor_spots(&full, argv[1], start);
	qsort(spot, nspot, sizeof *spot, by_key);
	int ncells = 0;
	for (int i = 0; i < nspot; i++) ncells += !i || spot[i].key != spot[i - 1].key;
	fprintf(stderr, "%d spots in %d cells; %d of %d fine triangles without a parent\n", nspot, ncells, lost, ao.nt);

	char path[512];
	snprintf(path, sizeof path, "%s/vis.bin", argv[1]);
	FILE *out = fopen(path, "wb");
	uint32_t head[3] = {full.pieces, ao.pieces, ncells};
	fwrite("VIS1", 1, 4, out);
	fwrite(head, 4, 3, out);
	uint8_t *seen = malloc(full.nt);
	uint32_t (*cellrow)[9] = calloc(ncells, sizeof *cellrow);
	for (int i = 0, c = -1; i < nspot; i++)
		if (!i || spot[i].key != spot[i - 1].key) cellrow[++c][0] = spot[i].key, memcpy(cellrow[c] + 5, orphans, 16);
	srand(2);
	for (int i = 0, extra = 0; i < nspot || (nspot && extra < 6000); i < nspot ? i++ : extra++) {
		float eye[3]; // every spot, then places picked at random in between them
		if (i < nspot)
			memcpy(eye, spot[i].p, 12);
		else {
			const Spot *a = &spot[rand() % nspot];
			for (int k = 0; k < 3; k++) eye[k] = a->p[k] + (rand() % 161 - 80) / 100.f * (k == 1 ? 0.5f : 1);
			if (blocked(&full, a->p, eye)) continue;
		}
		memset(seen, 0, full.nt);
		look(&full, eye, seen, NULL);
		uint32_t row[9] = {0};
		for (int t = 0; t < full.nt; t++)
			if (seen[t]) {
				int c = full.t[t].piece;
				row[1 + c / 32] |= 1u << (c % 32);
				for (int k = 0; k < 4; k++) row[5 + k] |= into[t][k];
			}
		for (int n = 0; n < 27; n++) { // it counts for the cells next door too, if it is near them
			float p[3] = {eye[0] + (n % 3 - 1) * MARGIN, eye[1] + (n / 3 % 3 - 1) * MARGIN / 2,
			              eye[2] + (n / 9 - 1) * MARGIN};
			uint32_t key = key_of(p);
			int from = 0, to = ncells;
			while (from < to) {
				int mid = (from + to) / 2;
				if (cellrow[mid][0] < key) from = mid + 1; else to = mid;
			}
			if (from < ncells && cellrow[from][0] == key)
				for (int k = 1; k < 9; k++) cellrow[from][k] |= row[k];
		}
	}
	double drawn = 0;
	for (int i = 0; i < ncells; i++)
		for (int c = 0; c < full.pieces; c++)
			if (cellrow[i][1 + c / 32] >> (c % 32) & 1) drawn += full.first[c + 1] - full.first[c];
	fwrite(cellrow, 36, ncells, out);
	fclose(out);
	if (argc > 2 && nspot) { // how good is it: places between the ones looked from
		FILE *back = fopen(path, "rb");
		uint32_t (*rows)[9] = malloc(ncells * sizeof *rows);
		fseek(back, 16, SEEK_SET);
		if (fread(rows, 36, ncells, back) != (size_t)ncells) die("short vis.bin");
		int tried = 0;
		double worst = 0;
		srand(1);
		for (int k = 0; k < 4000 && tried < 200; k++) {
			const Spot *a = &spot[rand() % nspot];
			float p[3] = {a->p[0] + (rand() % 141 - 70) / 100.f, a->p[1] + (rand() % 61 - 30) / 100.f, a->p[2] + (rand() % 141 - 70) / 100.f};
			if (blocked(&full, a->p, p)) continue;
			uint32_t key = key_of(p);
			for (int c = 0; c < ncells; c++)
				if (rows[c][0] == key) {
					long before_p = pixels, before_m = missed;
					look(&full, p, seen, rows[c] + 1);
					double share = (double)(missed - before_m) / (pixels - before_p + 1);
					if (share > worst) worst = share;
					tried++;
				}
		}
		printf("check: %d other places, %.4f%% of pixels missing, worst place %.3f%%\n", tried, 100.0 * missed / (pixels + 1), 100 * worst);
	}
	printf("%s: %d cells, %d%% of the triangles per cell on average\n", argv[1], ncells, ncells ? (int)(100 * drawn / ncells / full.nt) : 100);
	return 0;
}
