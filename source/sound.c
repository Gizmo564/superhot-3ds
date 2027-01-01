#include "sound.h"
#include <math.h>
#include <stdlib.h>

const char *const clip_name[CLIPS] = {"pistol", "shatter", "crush1", "crush2", "crush3", "piece1", "piece2", "piece3",
                                      "wall", "whiz", "spawn", "hit", "super", "hot",
                                      "shotgun", "rifle", "empty", "throw", "pickup", "swing", "slash", "thud", "cut", "break", "clank"};

// reach 0: heard the same everywhere. curve: (distance / reach, loudness) points;
// without one, loudness falls as near / distance
typedef struct { int first, count; float volume, wobble, reach, near; bool slows, placed; float curve[4][2]; int points; } Sound;
static const Sound KIND[SND_COUNT] = {
	[SND_SHOT] = {0, 1, 0.31f, 0, 0, 0, true, false},
	[SND_FOE_SHOT] = {0, 1, 0.75f, 0.4f, 50, 0, true, true, {{0, 0.99f}, {0.06f, 0.68f}, {1, 0.03f}}, 3},
	[SND_SHATTER] = {1, 1, 1, 0.4f, 30, 0, true, true, {{0, 0.55f}, {0.37f, 0.14f}, {1, 0}}, 3},
	[SND_CRUSH] = {2, 3, 1, 0.2f, 12, 0, true, true, {{0.03f, 0.99f}, {0.28f, 0.23f}, {0.55f, 0.04f}, {1, 0}}, 4},
	[SND_PIECE] = {5, 3, 1, 0, 500, 0.5f, true, true},
	[SND_WALL] = {8, 1, 1, 0, 500, 1.5f, true, true}, // louder than the prefab, which is barely audible
	[SND_WHIZ] = {9, 1, 1, 0, 500, 1, true, true},
	[SND_SPAWN] = {10, 1, 1, 0, 30, 0, true, true, {{0, 1}, {0.09f, 0.56f}, {1, 0.02f}}, 3},
	[SND_HIT] = {11, 1, 1, 0, 0, 0, false, false},
	[SND_SUPER] = {12, 1, 1, 0, 0, 0, false, false},
	[SND_HOT] = {13, 1, 1, 0, 0, 0, false, false},
	[SND_SHOTGUN] = {14, 1, 0.6f, 0.1f, 500, 3, true, true},
	[SND_RIFLE] = {15, 1, 0.45f, 0.1f, 500, 3, true, true},
	[SND_EMPTY] = {16, 1, 0.8f, 0, 0, 0, false, false},
	[SND_THROW] = {17, 1, 0.8f, 0.1f, 0, 0, true, false},
	[SND_PICKUP] = {18, 1, 0.8f, 0, 0, 0, false, false},
	[SND_SWING] = {19, 1, 0.8f, 0.15f, 0, 0, true, false},
	[SND_SLASH] = {20, 1, 0.8f, 0.15f, 0, 0, true, false},
	[SND_THUD] = {21, 1, 1, 0.15f, 500, 2, true, true},
	[SND_CUT] = {22, 1, 1, 0.1f, 500, 2, true, true},
	[SND_BREAK] = {23, 1, 1, 0.15f, 500, 2, true, true},
	[SND_CLANK] = {24, 1, 0.8f, 0.15f, 500, 1.5f, true, true},
};

static float random01(void) { return rand() / (float)RAND_MAX; }

int sound_clip(int kind) { return KIND[kind].first + rand() % KIND[kind].count; }
float sound_pitch(int kind) { return 1 + (random01() * 2 - 1) * KIND[kind].wobble; }
bool sound_slows(int kind) { return KIND[kind].slows; }

static float loudness(const Sound *s, float dist) {
	if (!s->points) return s->reach > 0 ? fminf(1, s->near / (dist + 1e-3f)) : 1;
	float x = dist / s->reach;
	if (x <= s->curve[0][0]) return s->curve[0][1];
	for (int i = 1; i < s->points; i++)
		if (x < s->curve[i][0]) {
			float k = (x - s->curve[i - 1][0]) / (s->curve[i][0] - s->curve[i - 1][0]);
			return s->curve[i - 1][1] + k * (s->curve[i][1] - s->curve[i - 1][1]);
		}
	return s->curve[s->points - 1][1];
}

void sound_mix(int kind, const float pos[3], const float ear[3], const float right[3], float *l, float *r) {
	const Sound *s = &KIND[kind];
	float d[3] = {pos[0] - ear[0], pos[1] - ear[1], pos[2] - ear[2]};
	float dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
	float gain = s->volume * loudness(s, dist), pan = 0;
	if (s->placed && dist > 0.05f) pan = 0.9f * (d[0] * right[0] + d[1] * right[1] + d[2] * right[2]) / dist;
	*l = gain * fminf(1, 1 - pan);
	*r = gain * fminf(1, 1 + pan);
}

float sound_time(float *scale, float time_scale, float dt) {
	float target = fminf(1, time_scale / 0.65f);
	*scale += (target - *scale) * fminf(1, dt * 6);
	if (*scale > 0.99f) *scale = 1;
	return (*scale - 0.01f) * 0.7f / 0.99f + 0.3f;
}
