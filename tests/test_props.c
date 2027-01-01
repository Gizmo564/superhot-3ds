// the throwables, the club and pipe, and the secret terminal, as each level.txt lays them
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "world.h"

int main(void) {
	int terminals = 0, props = 0, clubs = 0, bad = 0, highest = 0;
	for (int i = 0; i < 29; i++) {
		char path[64], line[160];
		snprintf(path, sizeof path, "romfs/levels/%02d/level.txt", i);
		FILE *f = fopen(path, "r");
		if (!f) return printf("FAIL no %s\n", path), 1;
		while (fgets(line, sizeof line, f)) {
			int model = -1;
			float p[3];
			char kind[32];
			if (sscanf(line, "secret %f %f %f %d", &p[0], &p[1], &p[2], &model) == 4) terminals++;
			else if (sscanf(line, "item %31s %f %f %f %d", kind, &p[0], &p[1], &p[2], &model) == 5) {
				if (!strcmp(kind, "prop")) props++;
				else clubs++;
			} else if (!strncmp(line, "item other", 10)) bad++;
			if (model > highest) highest = model;
		}
		fclose(f);
	}
	printf("%d terminals, %d props, %d clubs and pipes, %d left without a model, highest model %d\n", terminals, props, clubs, bad, highest);
	bool ok = terminals == 27 && !bad && highest < MAX_PROPS;
	printf(ok ? "pass\n" : "FAIL\n");
	return !ok;
}
