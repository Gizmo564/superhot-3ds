#include "say.h"
#include "world.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <math.h>

#define MAX_STEPS 64
static struct { char op; float t; char text[200]; } steps[MAX_STEPS];
// words that wait in a box: "a x y z hx hy hz delay text"
#define MAX_TELLS 16
static struct { float p[3], half[3], delay, t; bool in, done; char text[96]; } tells[MAX_TELLS];
static int ntells;
static float at_feet[3], last_feet[3], cool, still;
static bool pushing, moved, cam_done, told;
static char track[16];
bool say_block, say_camera, say_glitch, say_end;
static int nsteps, at;
static float wait, shown, each;
static char queue[64], *word;
bool say_new;
float say_size = 1;

// the game puts codes in front of '>': each D holds the word one turn longer, v makes it smaller
static char *take(char *w) {
	say_size = 1;
	shown = each;
	if (!w) return NULL;
	size_t n = strspn(w, "DdvS^");
	if (w[n] != '>') return w;
	for (size_t i = 0; i < n; i++) {
		if (w[i] == 'D') shown += each;
		if (w[i] == 'v') say_size *= 0.7f;
	}
	return w + n + 1;
}

void say_player(const float feet[3], bool push) {
	moved = fabsf(feet[0] - last_feet[0]) + fabsf(feet[2] - last_feet[2]) > 0.002f;
	memcpy(last_feet, feet, sizeof last_feet);
	memcpy(at_feet, feet, sizeof at_feet);
	pushing = push;
}

void say_camera_done(void) { cam_done = true; }

const char *say_music(void) {
	static char out[16];
	if (!track[0]) return NULL;
	strcpy(out, track);
	track[0] = 0;
	return out;
}

static bool inside(const float p[3], const float half[3]) {
	return fabsf(at_feet[0] - p[0]) < half[0] + 0.4f && fabsf(at_feet[2] - p[2]) < half[2] + 0.4f && fabsf(at_feet[1] + 1 - p[1]) < half[1] + 1;
}

// one of "a~b~c", picked at random, shown word by word
static void show(const char *list, float secs) {
	static int last = -1;
	int n = 1;
	for (const char *c = list; *c; c++) n += *c == '~';
	int pick = rand() % n;
	if (pick == last) pick = (pick + 1) % n;
	last = pick;
	while (pick--) list = strchr(list, '~') + 1;
	snprintf(queue, sizeof queue, "%.*s", (int)strcspn(list, "~"), list);
	each = secs;
	word = take(strtok(queue, "|"));
	say_new = word != NULL;
}

void say_load(const char *path) {
	ntells = 0; cool = still = 0; track[0] = 0;
	cam_done = told = say_block = say_camera = say_glitch = say_end = false;
	nsteps = at = 0;
	wait = shown = 0;
	word = NULL;
	FILE *f = fopen(path, "r");
	if (!f) return;
	char line[256];
	while (nsteps < MAX_STEPS && fgets(line, sizeof line, f)) {
		line[strcspn(line, "\r\n")] = 0;
		if (line[0] == 'a' && ntells < MAX_TELLS) {
			float *p = tells[ntells].p, *h = tells[ntells].half;
			int n = 0;
			if (sscanf(line, "a %f %f %f %f %f %f %f %n", p, p + 1, p + 2, h, h + 1, h + 2, &tells[ntells].delay, &n) >= 7 && n) {
				snprintf(tells[ntells].text, sizeof tells[0].text, "%s", line + n);
				tells[ntells].t = 0; tells[ntells].in = tells[ntells].done = false;
				ntells++;
			}
			continue;
		}
		int used = 0;
		steps[nsteps].text[0] = 0;
		if (line[0] == '@' || line[0] == 'c' || line[0] == 'z') steps[nsteps].op = line[0], steps[nsteps].t = 0, used = 2;
		else if (sscanf(line, "%c %f %n", &steps[nsteps].op, &steps[nsteps].t, &used) < 2) continue;
		if (used) snprintf(steps[nsteps].text, sizeof steps[0].text, "%s", line + used);
		nsteps++;
	}
	fclose(f);
}

const char *say_step(float rdt, float dt, int standing) {
	say_new = say_glitch = false;
	cool -= rdt;
	for (int i = 0; i < ntells; i++) {
		if (tells[i].done) continue;
		if (inside(tells[i].p, tells[i].half)) tells[i].in = true;
		if (tells[i].in && (tells[i].t += rdt) >= tells[i].delay) tells[i].done = true, show(tells[i].text, 0.4f);
	}
	if (word) { // each word of a line stays up for a moment, in real time
		shown -= rdt;
		if (shown <= 0) {
			word = take(strtok(NULL, "|"));
			say_new = word != NULL;
		}
	}
	while (at < nsteps) {
		char op = steps[at].op;
		if (op == 'n') {
			if (standing >= (int)steps[at].t) break;
		} else if (op == 't') {
			game_time_shift(steps[at].t, atof(steps[at].text));
		} else if (op == 's') {
			if (word) break; // the last line has not finished
			snprintf(queue, sizeof queue, "%s", steps[at].text);
			each = steps[at].t;
			word = take(strtok(queue, "|"));
			say_new = word != NULL;
		} else if (op == 'b') {
			say_block = steps[at].t > 0;
		} else if (op == 'q') {
			say_glitch = true;
		} else if (op == 'z') {
			snprintf(track, sizeof track, "%.15s", steps[at].text);
		} else if (op == 'e') {
			say_end = true;
		} else if (op == 'm') { // wait for the signal: pushing the pad glitches
			if (pushing && cool <= 0) say_glitch = true, cool = 0.5f;
			if (!told && wait > steps[at].t * 0.45f) show(steps[at].text, 0.4f), told = true;
			if ((wait += rdt) < steps[at].t) break;
			wait = 0; told = false;
		} else if (op == 'w') { // walk: stopping gets you told
			still = moved ? 0 : still + rdt;
			if (still > 1.5f && cool <= 0 && !word) show(steps[at].text, 0.4f), cool = 0.9f, still = 0;
			if ((wait += dt) < steps[at].t) break;
			wait = still = 0;
		} else if (op == 'h') { // stand still: moving starts the count again
			if (!told) show(steps[at].text, 1.1f), told = true, cool = 1.2f;
			if (moved && cool <= 0) show(strchr(steps[at].text, '~') ? strchr(steps[at].text, '~') + 1 : steps[at].text, 0.4f), wait = 0, cool = 1.2f;
			if ((wait += rdt) < steps[at].t) break;
			wait = 0; told = false;
		} else if (op == 'k') { // until fewer than n stand, with a word every five seconds
			if (standing >= (int)steps[at].t) {
				if ((wait += rdt) >= 5) show(steps[at].text, 1.1f), wait = 0;
				break;
			}
			wait = 0;
		} else if (op == '@') { // until the player is in the box
			float p[3], h[3];
			if (sscanf(steps[at].text, "%f %f %f %f %f %f", p, p + 1, p + 2, h, h + 1, h + 2) == 6 && !inside(p, h)) break;
		} else if (op == 'c') {
			float p[3], h[3];
			if (sscanf(steps[at].text, "%f %f %f %f %f %f", p, p + 1, p + 2, h, h + 1, h + 2) == 6 && inside(p, h)) cam_done = true;
			say_camera = !cam_done;
			if (!cam_done) break;
		} else { // 'g' game time, 'r' real time
			wait += op == 'g' ? dt : rdt;
			if (wait < steps[at].t) break;
			wait = 0;
		}
		at++;
	}
	return word;
}
