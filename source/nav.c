#include "nav.h"
#include <math.h>
#include <stdint.h>
#include <string.h>

#define MAX_POLYS 2560
#define MAX_LINKS 8192

static struct { uint16_t link, nlinks; uint8_t n; float v[6][3], y, x0, x1, z0, z1; } poly[MAX_POLYS];
static struct { uint16_t to; float ax, az, bx, bz; } link[MAX_LINKS];
static float dist[MAX_POLYS];       // walking distance to the goal from each polygon
static int16_t way[MAX_POLYS];      // the link to take from it
static int npolys, goal = -1;

void nav_load(FILE *f) {
	npolys = 0;
	goal = -1;
	uint32_t count, head[2];
	if (!f || fread(&count, 4, 1, f) != 1 || count > MAX_POLYS) return;
	int nlinks = 0;
	for (uint32_t i = 0; i < count; i++) {
		if (fread(head, 4, 2, f) != 2 || head[0] > 6 || nlinks + head[1] > MAX_LINKS) return;
		poly[i].n = head[0];
		poly[i].link = nlinks;
		poly[i].nlinks = head[1];
		if (fread(poly[i].v, 12, head[0], f) != head[0]) return;
		poly[i].y = 0;
		poly[i].x0 = poly[i].z0 = 1e9f;
		poly[i].x1 = poly[i].z1 = -1e9f;
		for (uint32_t k = 0; k < head[0]; k++) {
			const float *v = poly[i].v[k];
			poly[i].y += v[1] / head[0];
			poly[i].x0 = fminf(poly[i].x0, v[0]); poly[i].x1 = fmaxf(poly[i].x1, v[0]);
			poly[i].z0 = fminf(poly[i].z0, v[2]); poly[i].z1 = fmaxf(poly[i].z1, v[2]);
		}
		for (uint32_t k = 0; k < head[1]; k++, nlinks++) {
			uint32_t to;
			float e[4];
			if (fread(&to, 4, 1, f) != 1 || fread(e, 4, 4, f) != 4) return;
			link[nlinks].to = to;
			link[nlinks].ax = e[0]; link[nlinks].az = e[1]; link[nlinks].bx = e[2]; link[nlinks].bz = e[3];
		}
	}
	npolys = count;
}

// the closest point of polygon i to (x, z), and how far off it that is
static float closest(int i, float x, float z, float *cx, float *cz) {
	int pos = 0, neg = 0;
	float best = 1e9f;
	for (int k = 0; k < poly[i].n; k++) {
		const float *a = poly[i].v[k], *b = poly[i].v[(k + 1) % poly[i].n];
		float ex = b[0] - a[0], ez = b[2] - a[2], side = ex * (z - a[2]) - ez * (x - a[0]);
		if (side > 1e-4f) pos++;
		if (side < -1e-4f) neg++;
		float t = ((x - a[0]) * ex + (z - a[2]) * ez) / (ex * ex + ez * ez + 1e-9f);
		t = t < 0 ? 0 : t > 1 ? 1 : t;
		float px = a[0] + ex * t, pz = a[2] + ez * t, d = hypotf(x - px, z - pz);
		if (d < best) best = d, *cx = px, *cz = pz;
	}
	if (!pos || !neg) *cx = x, *cz = z, best = 0;
	return best;
}

// the polygon under p, or the nearest one: off sideways counts once, off in height counts double
static int find(const float p[3], float *cx, float *cz) {
	int found = -1;
	float best = 1e9f;
	for (int i = 0; i < npolys; i++) {
		float x, z, up = fabsf(poly[i].y - p[1]), high = 2 * (up > 0.5f ? up - 0.5f : 0);
		float box = fmaxf(fmaxf(poly[i].x0 - p[0], p[0] - poly[i].x1), fmaxf(poly[i].z0 - p[2], p[2] - poly[i].z1));
		if (box + high >= best) continue; // cannot beat what we have
		float d = closest(i, p[0], p[2], &x, &z) + high;
		if (d < best) { best = d; found = i; *cx = x; *cz = z; if (d == 0) break; }
	}
	return found;
}

// generous: tables, counters and the edges the floor stops short of still count
bool nav_near(const float p[3]) {
	for (int i = 0; i < npolys; i++) {
		if (p[0] < poly[i].x0 - 1.5f || p[0] > poly[i].x1 + 1.5f || p[2] < poly[i].z0 - 1.5f || p[2] > poly[i].z1 + 1.5f) continue;
		if (p[1] - poly[i].y > 2.4f || p[1] - poly[i].y < -1.5f) continue;
		float x, z;
		if (closest(i, p[0], p[2], &x, &z) < 1.5f) return true;
	}
	return npolys == 0;
}

bool nav_snap(float p[3]) {
	float x, z;
	int i = find(p, &x, &z);
	if (i < 0) return false;
	float off = hypotf(x - p[0], z - p[2]);
	if (off == 0 || off > 3 || fabsf(poly[i].y - p[1]) > 1.5f) return false;
	float mx = 0, mz = 0; // a step in from the edge, so that nobody stands half in a wall
	for (int k = 0; k < poly[i].n; k++) mx += poly[i].v[k][0] / poly[i].n, mz += poly[i].v[k][2] / poly[i].n;
	float len = hypotf(mx - x, mz - z), in = len > 0.2f ? 0.2f / len : 1;
	p[0] = x + (mx - x) * in;
	p[2] = z + (mz - z) * in;
	return true;
}

// shortest distances from the goal outwards: whatever gets shorter goes back in the queue
void nav_toward(const float to[3]) {
	float x, z;
	int g = find(to, &x, &z);
	if (g == goal) return;
	goal = g;
	static uint16_t queue[MAX_POLYS];
	static uint8_t queued[MAX_POLYS];
	static float mid[MAX_POLYS][2];
	memset(queued, 0, npolys);
	for (int i = 0; i < npolys; i++) dist[i] = 1e9f, way[i] = -1;
	if (g < 0) return;
	dist[g] = 0;
	mid[g][0] = x; mid[g][1] = z;
	queue[0] = g;
	for (int head = 0, waiting = 1; waiting; waiting--, head = (head + 1) % npolys) {
		int at = queue[head];
		queued[at] = 0;
		for (int k = poly[at].link; k < poly[at].link + poly[at].nlinks; k++) {
			int n = link[k].to;
			float ex = (link[k].ax + link[k].bx) / 2, ez = (link[k].az + link[k].bz) / 2;
			float d = dist[at] + hypotf(ex - mid[at][0], ez - mid[at][1]);
			if (d >= dist[n] - 0.01f) continue;
			dist[n] = d;
			mid[n][0] = ex; mid[n][1] = ez;
			for (int b = poly[n].link; b < poly[n].link + poly[n].nlinks; b++)
				if (link[b].to == at) way[n] = b;
			if (!queued[n]) queue[(head + waiting++) % npolys] = n, queued[n] = 1;
		}
	}
}

bool nav_next(const float from[3], float *gx, float *gz) {
	float x, z;
	int i = find(from, &x, &z);
	if (i < 0 || i == goal || way[i] < 0) return false;
	int k = way[i];
	// aim at the nearest point of the doorway, kept clear of its ends; once there, aim through it
	float ex = link[k].bx - link[k].ax, ez = link[k].bz - link[k].az, len = hypotf(ex, ez) + 1e-6f;
	float t = ((from[0] - link[k].ax) * ex + (from[2] - link[k].az) * ez) / (len * len);
	float edge = len > 1 ? 0.45f / len : 0.5f;
	t = t < edge ? edge : t > 1 - edge ? 1 - edge : t;
	*gx = link[k].ax + ex * t;
	*gz = link[k].az + ez * t;
	if (hypotf(*gx - from[0], *gz - from[2]) < 0.35f) {
		int n = link[k].to;
		float mx = 0, mz = 0;
		for (int c = 0; c < poly[n].n; c++) mx += poly[n].v[c][0] / poly[n].n, mz += poly[n].v[c][2] / poly[n].n;
		float l = hypotf(mx - *gx, mz - *gz) + 1e-6f;
		*gx += (mx - *gx) / l * 0.6f;
		*gz += (mz - *gz) / l * 0.6f;
	}
	return true;
}
