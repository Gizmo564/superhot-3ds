// Level 12: the swap aims through the jail bars.
// cc -O2 -DFAITHFUL -Isource tests/test_swap.c source/sound.c source/nav.c -lm -o /tmp/test_swap && /tmp/test_swap romfs
#include "../source/world.c"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
	char path[256];
	snprintf(path, sizeof path, "%s/levels/12/coll.bin", argv[1]);
	FILE *f = fopen(path, "rb");
	uint32_t h[2];
	if (!f || fread(h, 4, 2, f) != 2) return 1;
	float *tris = malloc(h[0] * 36);
	if (fread(tris, 36, h[0], f) != h[0]) return 1;
	fclose(f);
	world_init(tris, h[0], h[1]);
	snprintf(path, sizeof path, "%s/levels/12/level.txt", argv[1]);
	f = fopen(path, "r");
	char line[256];
	nsee = 0;
	while (fgets(line, sizeof line, f)) {
		float *s = see[nsee];
		if (!strncmp(line, "see ", 4) && sscanf(line + 4, "%f %f %f %f %f %f", s, s + 1, s + 2, s + 3, s + 4, s + 5) == 6) nsee++;
	}
	// straight at each fence panel from both sides: how much further does the swap see?
	int through = 0;
	for (int i = 0; i < nsee; i++) {
		float c[3] = {(see[i][0] + see[i][3]) / 2, (see[i][1] + see[i][4]) / 2 + 0.3f, (see[i][2] + see[i][5]) / 2};
		int thin = see[i][3] - see[i][0] < see[i][5] - see[i][2] ? 0 : 2;
		for (int side = -1; side <= 1; side += 2) {
			float o[3] = {c[0], c[1], c[2]}, d[3] = {0, 0, 0};
			o[thin] += side * 1.5f; d[thin] = -side;
			through_bars = false; float a = sight(o, d, 30);
			through_bars = true; float b = sight(o, d, 30);
			if (b > a + 0.1f) through++;
			printf("panel %d side %+d: stops %.2f, swap %.2f\n", i, side, a, b);
		}
	}
	// and down through the floor grate
	float o[3] = {12.5f, 3.0f, -15.8f}, down[3] = {0, -1, 0};
	through_bars = false; float a = sight(o, down, 30);
	through_bars = true; float b = sight(o, down, 30);
	printf("grate: stops %.2f, swap %.2f\n", a, b);
	if (b > a + 0.1f) through++;
	printf("%s swap sees past the bars from %d places\n", through ? "ok  " : "FAIL", through);
	return !through;
}
