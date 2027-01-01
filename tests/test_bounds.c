// Every place a level puts you or anything else must count as on the floor, or the out-of-bounds guard is wrong.
// cc -O2 -Isource tests/test_bounds.c source/nav.c -lm -o /tmp/test_bounds && /tmp/test_bounds romfs
#include "../source/nav.h"
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
	int bad = 0;
	for (int level = 0; level < 40; level++) {
		char path[256], line[256];
		snprintf(path, sizeof path, "%s/levels/%02d/level.txt", argv[1], level);
		FILE *f = fopen(path, "r");
		if (!f) break;
		snprintf(path, sizeof path, "%s/levels/%02d/nav.bin", argv[1], level);
		FILE *n = fopen(path, "rb");
		nav_load(n);
		if (n) fclose(n);
		while (fgets(line, sizeof line, f)) {
			float p[3];
			const char *what = NULL;
			if (sscanf(line, "start %f %f %f", p, p + 1, p + 2) == 3) p[1] -= 1.3f, what = "start";
			else if (sscanf(line, "enemy %*d %*s %f %f %f", p, p + 1, p + 2) == 3) what = "enemy";
			if (what && !nav_near(p)) printf("level %02d: %s off the floor at %.1f %.1f %.1f\n", level, what, p[0], p[1], p[2]), bad++;
		}
		fclose(f);
	}
	printf("%d off\n", bad);
	return 0;
}
