// Can you get anywhere from the start? Walks a grid from where you begin (gates as at the start, then open)
// and says which enemy places you can neither walk up to nor see.
// gcc -O2 -Wall -Isource tests/test_reach.c source/world.c source/sound.c -lm -o /tmp/test_reach && /tmp/test_reach romfs [level]
#include "world.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "glass.h"

#define MAXN 200000
static float node[MAXN][3];
static unsigned char seen[1 << 22];
static int n;

static int key(const float *p) {
	unsigned x = (unsigned)lroundf(p[0] / 0.4f), y = (unsigned)lroundf(p[1] / 0.8f), z = (unsigned)lroundf(p[2] / 0.4f);
	return (x * 73856093u ^ y * 19349663u ^ z * 83492791u) & ((1 << 22) - 1);
}
static void add(const float *p) {
	int k = key(p);
	if (!seen[k] && n < MAXN) seen[k] = 1, memcpy(node[n++], p, 12);
}

int main(int argc, char **argv) {
	int only = argc > 2 ? atoi(argv[2]) : -1;
	for (int level = 0; level < 30; level++) {
		if (only >= 0 && level != only) continue;
		char path[512];
		snprintf(path, sizeof path, "%s/levels/%02d/coll.bin", argv[1], level);
		FILE *f = fopen(path, "rb");
		if (!f) continue;
		uint32_t h[2], ns;
		if (fread(h, 4, 2, f) != 2) return 1;
		float *tris = malloc(h[0] * 36), spawn[4];
		if (fread(tris, 36, h[0], f) != h[0]) return 1;
		fclose(f);
		static uint32_t range[MAX_PANES][2];
		uint32_t glass_end;
		snprintf(path, sizeof path, "%s/levels/%02d/glass.bin", argv[1], level);
		read_glass(path, range, &glass_end);
		snprintf(path, sizeof path, "%s/levels/%02d/level_full.bin", argv[1], level);
		f = fopen(path, "rb");
		fseek(f, 8, SEEK_SET);
		if (fread(spawn, 4, 4, f) != 4) return 1;
		fclose(f);
		static Spawn sp[MAX_SPAWNS];
		snprintf(path, sizeof path, "%s/levels/%02d/spawns.bin", argv[1], level);
		f = fopen(path, "rb");
		if (fread(&ns, 4, 1, f) != 1 || ns > MAX_SPAWNS || fread(sp, sizeof(Spawn), ns, f) != ns) return 1;
		fclose(f);
		for (int open = 0; open < 2; open++) {
			// second pass: windows broken and gates open
			if (!world_init(tris + (open ? glass_end * 9 : 0), h[0] - (open ? glass_end : 0), h[1] - (open ? glass_end : 0))) return 1;
			world_set_doors(open);
			memset(seen, 0, sizeof seen);
			n = 0;
			float s[3] = {spawn[0], spawn[1] - PLAYER_EYE_DEFAULT, spawn[2]}, g;
			if (world_ground(s, &g)) s[1] = g;
			add(s);
			float low = s[1];
			for (int i = 0; i < n; i++)
				for (int d = 0; d < 16; d++) {
					float p[3] = {node[i][0], node[i][1], node[i][2]}, vy = 0, a = d * 6.2832f / 16;
					for (int k = 0; k < 8; k++) world_move(p, cosf(a) * 0.07f, sinf(a) * 0.07f), world_fall(p, &vy, 1.0f / 60);
					for (int k = 0; k < 90 && (vy < -0.5f); k++) world_fall(p, &vy, 1.0f / 60);
					if (p[1] < s[1] - 40 || fabsf(p[0] - s[0]) > 90 || fabsf(p[2] - s[2]) > 90) continue;
					if (p[1] < low) low = p[1];
					add(p);
					// and with jumps: standing, walking and running (the game is 1.5 times faster in the air)
					for (int pace = 0; pace < 3; pace++) {
						float q[3] = {node[i][0], node[i][1], node[i][2]}, up = JUMP_SPEED, v = WALK_SPEED * 0.75f * pace / 60;
						if (!world_grounded(q)) break;
						for (int k = 0; k < 240 && (k < 2 || !world_grounded(q)); k++) {
							world_move(q, cosf(a) * v, sinf(a) * v);
							world_fall(q, &up, 1.0f / 60);
						}
						if (world_grounded(q) && q[1] > s[1] - 40 && fabsf(q[0] - s[0]) <= 90 && fabsf(q[2] - s[2]) <= 90) add(q);
					}
				}
			// the level's terminal: somewhere you can walk to within its 2.5 m, with nothing solid in the way
			snprintf(path, sizeof path, "%s/levels/%02d/level.txt", argv[1], level);
			f = fopen(path, "r");
			char line[160];
			float t[3];
			while (f && fgets(line, sizeof line, f)) {
				if (sscanf(line, "secret %f %f %f", t, t + 1, t + 2) != 3) continue;
				int near = 0, clear = 0;
				float closest = 1e9f;
				for (int i = 0; i < n; i++) {
					float eye[3] = {node[i][0], node[i][1] + 1.6f, node[i][2]}, v[3] = {t[0] - eye[0], t[1] + 0.9f - eye[1], t[2] - eye[2]};
					float flat = hypotf(v[0], v[2]), len = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
					if (flat + fabsf(node[i][1] - t[1]) < closest) closest = flat + fabsf(node[i][1] - t[1]);
					if (flat > 2.5f) continue; // the game asks no more than this
					near++;
					for (int k = 0; k < 3; k++) v[k] /= len;
					if (world_ray(eye, v, len, 0) >= len - 0.7f) clear++;
				}
				printf("%2d %s: terminal %s (%d places near, %d in sight, closest %.1f)\n", level, open ? "open " : "start",
				       clear ? "ok" : "UNREACHED", near, clear, closest);
			}
			if (f) fclose(f);
			// the boxes a script waits for (say.txt '@', 'c' and 'a'): can you stand in them?
			snprintf(path, sizeof path, "%s/levels/%02d/say.txt", argv[1], level);
			f = fopen(path, "r");
			while (f && fgets(line, sizeof line, f)) {
				float c[3], h[3];
				if (!strchr("@ca", line[0]) || line[1] != ' ' || sscanf(line + 2, "%f %f %f %f %f %f", c, c + 1, c + 2, h, h + 1, h + 2) != 6) continue;
				int in = 0;
				for (int i = 0; i < n; i++)
					in += fabsf(node[i][0] - c[0]) < h[0] + 0.4f && fabsf(node[i][2] - c[2]) < h[2] + 0.4f && fabsf(node[i][1] + 1 - c[1]) < h[1] + 1;
				printf("%2d %s: box %c %.1f,%.1f,%.1f %s\n", level, open ? "open " : "start", line[0], c[0], c[1], c[2], in ? "ok" : "UNREACHED");
			}
			if (f) fclose(f);
			int walk = 0, see = 0;
			char lost[2048] = "";
			for (uint32_t e = 0; e < ns; e++) {
				float chest[3] = {sp[e].x, sp[e].y + 1.2f, sp[e].z};
				bool near = false, sight = false;
				for (int i = 0; i < n && !near; i++) {
					if (hypotf(node[i][0] - sp[e].x, node[i][2] - sp[e].z) < 2 && fabsf(node[i][1] - sp[e].y) < 1.2f) near = true;
					if (sight || i % 7) continue;
					float eye[3] = {node[i][0], node[i][1] + 1.6f, node[i][2]}, v[3] = {chest[0] - eye[0], chest[1] - eye[1], chest[2] - eye[2]};
					float len = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
					if (len < 25 && len > 0.1f) { for (int k = 0; k < 3; k++) v[k] /= len; sight = world_ray(eye, v, len, 0) >= len - 0.3f; }
				}
				if (near) walk++;
				else if (sight) see++;
				else {
					snprintf(lost + strlen(lost), sizeof lost - strlen(lost), " [w%u %.1f,%.1f,%.1f", sp[e].wave, sp[e].x, sp[e].y, sp[e].z);
					int best = 0; // what is in the way from the closest place you can stand
					for (int i = 1; i < n; i++) if (hypotf(node[i][0] - sp[e].x, node[i][2] - sp[e].z) + fabsf(node[i][1] - sp[e].y) < hypotf(node[best][0] - sp[e].x, node[best][2] - sp[e].z) + fabsf(node[best][1] - sp[e].y)) best = i;
					float eye[3] = {node[best][0], node[best][1] + 1.2f, node[best][2]}, v[3] = {chest[0] - eye[0], chest[1] - eye[1], chest[2] - eye[2]};
					float len = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
					for (int k = 0; k < 3; k++) v[k] /= len;
					float t = world_ray(eye, v, len, 0);
					snprintf(lost + strlen(lost), sizeof lost - strlen(lost), " near %.1f,%.1f,%.1f hit %.1f,%.1f,%.1f]", eye[0], eye[1], eye[2], eye[0] + v[0] * t, eye[1] + v[1] * t, eye[2] + v[2] * t);
				}
			}
			printf("%2d %s: %5d places, start %.1f lowest %.1f, %2u foes: %d walk to, %d only seen%s%s\n",
			       level, open ? "open " : "start", n, s[1], low, ns, walk, see, *lost ? ", LOST" : "", lost);
		}
		free(tris);
	}
	return 0;
}
