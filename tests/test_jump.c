// gcc -O2 -Wall -Isource tests/test_jump.c source/world.c source/sound.c source/nav.c -lm -o /tmp/test_jump && /tmp/test_jump
#include "world.h"
#include <stdio.h>
#include <math.h>
static int bad;
static void check(const char *what, bool ok) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); bad |= !ok; }
// a flat square at height y
#define FLAT(x0, x1, y) x0, y, -10, x1, y, -10, x1, y, 10, x0, y, -10, x1, y, 10, x0, y, 10

// walk along x, jumping at 'from'; returns the highest point
static float run(float feet[3], float from, int frames) {
	float vy = 0, top = feet[1];
	bool jumped = false;
	for (int i = 0; i < frames; i++) {
		if (!jumped && feet[0] >= from && world_grounded(feet)) vy = JUMP_SPEED, jumped = true;
		world_move(feet, WALK_SPEED * (jumped ? 1.5f : 1) / 60, 0);
		world_fall(feet, &vy, 1.0f / 60);
		if (feet[1] > top) top = feet[1];
	}
	return top;
}

int main(void) {
	static const float open[] = {FLAT(-10, 20, 0)};
	world_init(open, 2, 2);
	float a[3] = {0, 0, 0}, top = run(a, 1, 90);
	printf("apex %.2f\n", top);
	check("rises about 1.3 m", top > 1.15f && top < 1.45f);
	check("lands again", fabsf(a[1]) < 0.01f);
	// a wall one metre high across the way
	static const float wall[] = {FLAT(-10, 20, 0), 3, 0, -10, 3, 1, -10, 3, 1, 10, 3, 0, -10, 3, 1, 10, 3, 0, 10};
	world_init(wall, 4, 4);
	float b[3] = {0, 0, 0};
	check("auto-hop sees it", world_hoppable((float[3]){2.5f, 0, 0}, 1, 0));
	run(b, 100, 90);
	check("walking is stopped by it", b[0] < 3);
	float c[3] = {0, 0, 0};
	run(c, 2.2f, 90);
	check("a jump clears it", c[0] > 4);
	static const float roof[] = {FLAT(-10, 20, 0), FLAT(-10, 20, 2.2f)};
	world_init(roof, 4, 4);
	float d[3] = {0, 0, 0};
	top = run(d, 1, 90);
	check("a ceiling stops it", top < 0.55f);
	return bad;
}
