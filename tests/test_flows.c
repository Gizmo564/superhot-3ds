// Does 99DOG1's and 22HACKER's script run to its end? A player who does what is asked: walks, stops,
// goes to each box in turn and then strikes the body.
// cc -O2 -Isource tests/test_flows.c source/say.c -lm -o /tmp/flows && /tmp/flows romfs
#include "say.h"
#include <stdio.h>
#include <string.h>

void game_time_shift(float secs, float speed) { (void)secs; (void)speed; }

int main(int argc, char **argv) {
	int failed = 0;
	for (int level = 12; level <= 19; level += 7) {
		char path[512], line[256];
		float box[16][3];
		int nbox = 0, at = 0;
		snprintf(path, sizeof path, "%s/levels/%02d/say.txt", argv[1], level);
		FILE *f = fopen(path, "r");
		while (f && fgets(line, sizeof line, f))
			if ((line[0] == '@' || line[0] == 'c') && nbox < 16 && sscanf(line + 2, "%f %f %f", box[nbox], box[nbox] + 1, box[nbox] + 2) == 3) nbox++;
		if (!f) return 1;
		fclose(f);
		say_load(path);
		float feet[3] = {0}, t = 0, waited = 0;
		int standing = 1, words = 0, glitches = 0, cameras = 0;
		bool was = false;
		for (; t < 200 && !say_end; t += 1.0f / 60) {
			bool walk = t < 25 && (int)(t / 3) % 2 == 0; // walk and stop by turns, then keep still
			if (walk) feet[0] += 0.05f;
			if (at < nbox && (waited += 1.0f / 60) > 8) { // on to the next box
				feet[0] = box[at][0]; feet[1] = box[at][1] - 1; feet[2] = box[at][2];
				at++, waited = 0;
			}
			if (level == 19 && at == nbox && (waited += 1.0f / 60) > 20) standing = 0;
			say_player(feet, walk);
			const char *w = say_step(1.0f / 60, 1.0f / 60, standing);
			if (say_new && w && *w) words++;
			glitches += say_glitch;
			if (say_camera && !was) cameras++;
			was = say_camera;
			say_music();
		}
		printf("%02d: %s after %.0f s, %d words, %d glitches, %d camera, %d boxes\n", level, say_end ? "ends" : "FAIL stuck", t, words, glitches, cameras, nbox);
		failed |= !say_end || (level == 19 && cameras != 1);
	}
	return failed;
}
