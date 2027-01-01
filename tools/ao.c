// bakes shading into the corners: romfs/level_full.bin -> romfs/level_ao.bin, same layout
// gcc -O2 -Isource tools/ao.c source/world.c source/sound.c -lm -o /tmp/ao && /tmp/ao romfs [min edge]
#include "world.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REACH 0.9f
#define STRENGTH 0.42f
static float MIN_EDGE = 0.45f; // argv[2] raises it for big levels
#define MAX_OUT 60000 // vertices a chunk may have

static float shade(const Vtx *p, const float *n, const float *mid) {
	// just off the surface and a little inwards, so a corner does not hit its own wall edge on
	float o[3] = {p->x + n[0] * 0.03f, p->y + n[1] * 0.03f, p->z + n[2] * 0.03f}, in[3] = {mid[0] - p->x, mid[1] - p->y, mid[2] - p->z};
	float l = sqrtf(in[0] * in[0] + in[1] * in[1] + in[2] * in[2]) + 1e-6f;
	for (int k = 0; k < 3; k++) o[k] += in[k] / l * fminf(0.06f, l * 0.5f);
	float t[3] = {fabsf(n[0]) < 0.9f, fabsf(n[0]) < 0.9f ? 0 : 1, 0}, u[3], v[3];
	u[0] = n[1] * t[2] - n[2] * t[1]; u[1] = n[2] * t[0] - n[0] * t[2]; u[2] = n[0] * t[1] - n[1] * t[0];
	l = sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
	for (int k = 0; k < 3; k++) u[k] /= l;
	v[0] = n[1] * u[2] - n[2] * u[1]; v[1] = n[2] * u[0] - n[0] * u[2]; v[2] = n[0] * u[1] - n[1] * u[0];
	float hit = 0;
	for (int i = 0; i < 48; i++) { // spread evenly, weighted towards straight out
		float r = sqrtf((i + 0.5f) / 48), a = i * 2.39996f, x = r * cosf(a), y = r * sinf(a), z = sqrtf(1 - r * r), d[3];
		for (int k = 0; k < 3; k++) d[k] = u[k] * x + v[k] * y + n[k] * z;
		float far = world_ray(o, d, REACH, 0);
		if (far < REACH) hit += 1 - far / REACH;
	}
	return 1 - STRENGTH * fminf(1, hit / 48 * 1.6f);
}

static Vtx out[MAX_OUT * 2];
static int nout;

static Vtx between(const Vtx *a, const Vtx *b) {
	return (Vtx){(a->x + b->x) / 2, (a->y + b->y) / 2, (a->z + b->z) / 2, (a->r + b->r) / 2, (a->g + b->g) / 2, (a->b + b->b) / 2, 255};
}

// split the longest side wherever the shading at its middle is not what a straight blend would give
static void tri(Vtx a, float sa, Vtx b, float sb, Vtx c, float sc, const float *n, int depth) {
	Vtx v[3] = {a, b, c};
	float s[3] = {sa, sb, sc}, len[3];
	for (int i = 0; i < 3; i++) {
		const Vtx *p = &v[i], *q = &v[(i + 1) % 3];
		len[i] = hypotf(hypotf(p->x - q->x, p->y - q->y), p->z - q->z);
	}
	int e = len[1] > len[0] ? 1 : 0;
	if (len[2] > len[e]) e = 2;
	if (depth < 12 && len[e] > MIN_EDGE && nout < MAX_OUT - 3000) {
		int i = e, j = (e + 1) % 3, k = (e + 2) % 3;
		Vtx m = between(&v[i], &v[j]);
		float mid[3] = {(a.x + b.x + c.x) / 3, (a.y + b.y + c.y) / 3, (a.z + b.z + c.z) / 3};
		float sm = shade(&m, n, mid);
		// a corner's shade must not smear across a wide face: keep splitting wherever it changes
		float hi = fmaxf(s[0], fmaxf(s[1], s[2])), lo = fminf(s[0], fminf(s[1], s[2]));
		if (fabsf(sm - (s[i] + s[j]) / 2) > 0.04f || (hi - lo > 0.07f && len[e] > 0.9f) || (len[e] > 2.5f && depth < 6)) {
			tri(v[i], s[i], m, sm, v[k], s[k], n, depth + 1);
			tri(m, sm, v[j], s[j], v[k], s[k], n, depth + 1);
			return;
		}
	}
	for (int i = 0; i < 3; i++) {
		Vtx q = v[i];
		q.r *= s[i]; q.g *= s[i]; q.b *= s[i];
		out[nout++] = q;
	}
}

int main(int argc, char **argv) {
	if (argc > 2) MIN_EDGE = atof(argv[2]);
	char path[512];
	snprintf(path, sizeof path, "%s/coll.bin", argv[1]);
	FILE *f = fopen(path, "rb");
	uint32_t nt[2];
	if (!f || fread(nt, 4, 2, f) != 2) return 1;
	float *col = malloc(nt[0] * 36);
	if (fread(col, 36, nt[0], f) != nt[0] || !world_init(col, nt[0], nt[1])) return 1;
	fclose(f);
	snprintf(path, sizeof path, "%s/level_full.bin", argv[1]);
	f = fopen(path, "rb");
	snprintf(path, sizeof path, "%s/level_ao.bin", argv[1]);
	FILE *o = fopen(path, "wb");
	uint32_t head[2];
	float spawn[4];
	if (!f || !o || fread(head, 4, 2, f) != 2 || fread(spawn, 4, 4, f) != 4) return 1;
	fwrite(head, 4, 2, o);
	fwrite(spawn, 4, 4, o);
	long before = 0, after = 0, up = 0, down = 0;
	for (uint32_t c = 0; c < head[1]; c++) {
		float ball[4];
		uint32_t n[2];
		if (fread(ball, 4, 4, f) != 4 || fread(n, 4, 2, f) != 2) return 1;
		Vtx *v = malloc(n[0] * sizeof *v);
		uint16_t *ix = malloc((n[1] * 2 + 3) & ~3u);
		if (fread(v, sizeof *v, n[0], f) != n[0] || fread(ix, 1, (n[1] * 2 + 3) & ~3u, f) != ((n[1] * 2 + 3) & ~3u)) return 1;
		nout = 0;
		for (uint32_t i = 0; i < n[1]; i += 3) {
			Vtx a = v[ix[i]], b = v[ix[i + 1]], d = v[ix[i + 2]];
			float e1[3] = {b.x - a.x, b.y - a.y, b.z - a.z}, e2[3] = {d.x - a.x, d.y - a.y, d.z - a.z};
			float nm[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
			float l = sqrtf(nm[0] * nm[0] + nm[1] * nm[1] + nm[2] * nm[2]);
			if (l < 1e-9f) continue;
			for (int k = 0; k < 3; k++) nm[k] /= l;
			up += nm[1] > 0.9f; down += nm[1] < -0.9f;
			float mid[3] = {(a.x + b.x + d.x) / 3, (a.y + b.y + d.y) / 3, (a.z + b.z + d.z) / 3};
			tri(a, shade(&a, nm, mid), b, shade(&b, nm, mid), d, shade(&d, nm, mid), nm, 0);
		}
		// share identical corners again
		Vtx *uv = malloc(nout * sizeof *uv);
		uint16_t *ui = calloc(nout + 2, 2);
		int nu = 0;
		for (int i = 0; i < nout; i++) {
			int k = nu - 1;
			while (k >= 0 && memcmp(&uv[k], &out[i], sizeof *uv)) k--;
			if (k < 0) uv[k = nu++] = out[i];
			ui[i] = k;
		}
		uint32_t m[2] = {nu, nout};
		fwrite(ball, 4, 4, o);
		fwrite(m, 4, 2, o);
		fwrite(uv, sizeof *uv, nu, o);
		fwrite(ui, 1, (nout * 2 + 3) & ~3, o);
		before += n[1] / 3; after += nout / 3;
		free(v); free(ix); free(uv); free(ui);
	}
	printf("triangles %ld -> %ld (floors facing up %ld, down %ld)\n", before, after, up, down);
	fclose(o);
	return 0;
}
