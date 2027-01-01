#include "say.h"
#include "world.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_STEPS 64
static struct { char op; float t; char text[64]; } steps[MAX_STEPS];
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

void say_load(const char *path) {
	nsteps = at = 0;
	wait = shown = 0;
	word = NULL;
	FILE *f = fopen(path, "r");
	if (!f) return;
	char line[128];
	while (nsteps < MAX_STEPS && fgets(line, sizeof line, f)) {
		line[strcspn(line, "\r\n")] = 0;
		int used = 0;
		steps[nsteps].text[0] = 0;
		if (sscanf(line, "%c %f %n", &steps[nsteps].op, &steps[nsteps].t, &used) < 2) continue;
		if (used) snprintf(steps[nsteps].text, sizeof steps[0].text, "%s", line + used);
		nsteps++;
	}
	fclose(f);
}

const char *say_step(float rdt, float dt, int standing) {
	say_new = false;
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
			each = steps[at].t * 2;
			word = take(strtok(queue, "|"));
			say_new = word != NULL;
		} else { // 'g' game time, 'r' real time
			wait += op == 'g' ? dt : rdt;
			if (wait < steps[at].t) break;
			wait = 0;
		}
		at++;
	}
	return word;
}
