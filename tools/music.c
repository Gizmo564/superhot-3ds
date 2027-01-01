// the long version of tools/adpcm.py, for music: 16-bit stereo on stdin to <name>_0.adp and <name>_1.adp
//   sh tools/music.sh        (run from port/)
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

// eight two-tap predictors that suit this sound
static void predictors(const int16_t *x, int n, int c[8][2]) {
	int frames = n / 14, used = 0;
	double (*best)[2] = malloc(frames * sizeof *best);
	for (int f = 0; f < frames; f++) {
		double aa = 0, ab = 0, bb = 0, ay = 0, by = 0;
		int loud = 0;
		for (int i = f * 14 + 2; i < f * 14 + 14; i++) {
			double a = x[i - 1], b = x[i - 2], y = x[i];
			aa += a * a; ab += a * b; bb += b * b; ay += a * y; by += b * y;
			loud |= abs(x[i]) > 64;
		}
		double det = aa * bb - ab * ab;
		if (!loud || fabs(det) < 1) continue;
		best[used][0] = fmax(-1.99, fmin(1.99, (ay * bb - by * ab) / det));
		best[used++][1] = fmax(-1.99, fmin(1.99, (by * aa - ay * ab) / det));
	}
	double mid[8][2];
	for (int k = 0; k < 8; k++) memcpy(mid[k], best[(long)k * (used - 1) / 7], sizeof mid[k]);
	for (int round = 0; round < 20; round++) {
		double sum[8][3] = {{0}};
		for (int i = 0; i < used; i++) {
			int near = 0;
			for (int k = 1; k < 8; k++)
				if (hypot(best[i][0] - mid[k][0], best[i][1] - mid[k][1]) < hypot(best[i][0] - mid[near][0], best[i][1] - mid[near][1])) near = k;
			sum[near][0] += best[i][0]; sum[near][1] += best[i][1]; sum[near][2]++;
		}
		for (int k = 0; k < 8; k++)
			if (sum[k][2]) mid[k][0] = sum[k][0] / sum[k][2], mid[k][1] = sum[k][1] / sum[k][2];
	}
	for (int k = 0; k < 8; k++) c[k][0] = lrint(mid[k][0] * 2048), c[k][1] = lrint(mid[k][1] * 2048);
	free(best);
}

static void write_side(const char *path, const int16_t *x, int n) {
	int c[8][2], h1 = 0, h2 = 0;
	predictors(x, n, c);
	FILE *out = fopen(path, "wb");
	uint32_t samples = n;
	fwrite("ADP1", 4, 1, out);
	fwrite(&samples, 4, 1, out);
	for (int k = 0; k < 8; k++)
		for (int j = 0; j < 2; j++) { int16_t v = c[k][j]; fwrite(&v, 2, 1, out); }
	for (int at = 0; at < n; at += 14) {
		double least = 1e300;
		int pick = 0, step = 0, nib[14], n1 = 0, n2 = 0;
		for (int p = 0; p < 8; p++)
			for (int shift = 0; shift <= 12; shift++) {
				int a = h1, b = h2, try[14], i;
				double err = 0;
				for (i = 0; i < 14 && err < least; i++) {
					int guess = 1024 + c[p][0] * a + c[p][1] * b;
					int q = clamp(lrint((x[at + i] * 2048.0 - guess) / (2048 << shift)), -8, 7);
					int v = clamp((q * (2048 << shift) + guess) >> 11, -32768, 32767);
					err += (double)(v - x[at + i]) * (v - x[at + i]);
					try[i] = q & 15;
					b = a; a = v;
				}
				if (err < least) least = err, pick = p, step = shift, n1 = a, n2 = b, memcpy(nib, try, sizeof nib);
			}
		h1 = n1; h2 = n2;
		uint8_t frame[8] = {pick << 4 | step};
		for (int j = 0; j < 7; j++) frame[j + 1] = nib[j * 2] << 4 | nib[j * 2 + 1];
		fwrite(frame, 8, 1, out);
	}
	fclose(out);
}

int main(int argc, char **argv) {
	int cap = 1 << 22, n = 0;
	int16_t *both = malloc(cap * 4), pair[2];
	while (fread(pair, 4, 1, stdin) == 1) {
		if (n == cap) both = realloc(both, (cap *= 2) * 4);
		memcpy(both + n++ * 2, pair, 4);
	}
	n = n / 14 * 14;
	int16_t *x = malloc(n * 2);
	for (int side = 0; side < 2; side++) {
		for (int i = 0; i < n; i++) x[i] = both[i * 2 + side];
		char path[256];
		snprintf(path, sizeof path, "%s_%d.adp", argv[1], side);
		write_side(path, x, n);
		printf("%s: %.1f s\n", path, n / 22050.0);
	}
	return 0;
}
