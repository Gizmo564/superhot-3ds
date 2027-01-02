#include "nav.h"
#include "tune.h"
#include "world.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "pyramid.h"

#define RADIUS 0.3f
#define STEP_UP 0.4f
#define MAX_BULLETS 48

// ---------------- level collision: triangles in a 1 m grid ----------------
static const float *T;
static float min_x, min_z;
static int gw, gh;
static uint32_t *start, *list, door_first;
static bool doors_open;
void world_set_doors(bool open) { doors_open = open; }
// panes of glass come first: broken ones stop blocking, and enemies look through the rest
static uint32_t pane[MAX_PANES][2], npanes, glass_end;
static bool pane_gone[MAX_PANES], see_through;
static int8_t pane_door[MAX_PANES]; // the door a pane is set in, plus one (0: in a wall)
static int last_tri;
static int pane_at(uint32_t tri) {
	for (uint32_t k = 0; k < npanes; k++)
		if (tri - pane[k][0] < pane[k][1]) return k;
	return -1;
}
void game_glass(int n, uint32_t range[][2]) {
	npanes = n;
	glass_end = 0;
	for (int k = 0; k < n; k++) {
		pane[k][0] = range[k][0]; pane[k][1] = range[k][1];
		pane_gone[k] = false;
		glass_end = range[k][0] + range[k][1];
	}
}
bool game_pane_broken(int k) { return pane_gone[k]; }
static bool glass_skip(uint32_t i) {
	int k = pane_at(i);
	return see_through || pane_gone[k] || (doors_open && pane_door[k]); // it has swung away with its door
}
int game_pane_door(int k) { return pane_door[k] - 1; }
// the gate triangles come last; once the gates open they stop blocking
#define SKIP(i) ((doors_open && (i) >= door_first) || ((i) < glass_end && glass_skip(i)))

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void tri_cells(const float *t, int *x0, int *x1, int *z0, int *z1) {
	float ax = fminf(t[0], fminf(t[3], t[6])), bx = fmaxf(t[0], fmaxf(t[3], t[6]));
	float az = fminf(t[2], fminf(t[5], t[8])), bz = fmaxf(t[2], fmaxf(t[5], t[8]));
	*x0 = clampi((int)floorf(ax - min_x), 0, gw - 1); *x1 = clampi((int)floorf(bx - min_x), 0, gw - 1);
	*z0 = clampi((int)floorf(az - min_z), 0, gh - 1); *z1 = clampi((int)floorf(bz - min_z), 0, gh - 1);
}

static float (*bounds)[6]; // each triangle's box: x, y, z lows then highs, so that most tests end early
bool world_init(const float *tris, uint32_t n, uint32_t doors) {
	free(bounds);
	bounds = malloc(n * sizeof *bounds);
	if (!bounds) return false;
	for (uint32_t i = 0; i < n; i++)
		for (int k = 0; k < 3; k++) {
			const float *t = tris + i * 9;
			bounds[i][k] = fminf(t[k], fminf(t[k + 3], t[k + 6]));
			bounds[i][k + 3] = fmaxf(t[k], fmaxf(t[k + 3], t[k + 6]));
		}
	T = tris;
	door_first = doors;
	float max_x = -1e9f, max_z = -1e9f;
	min_x = min_z = 1e9f;
	for (uint32_t i = 0; i < n * 3; i++) {
		min_x = fminf(min_x, T[i * 3]); max_x = fmaxf(max_x, T[i * 3]);
		min_z = fminf(min_z, T[i * 3 + 2]); max_z = fmaxf(max_z, T[i * 3 + 2]);
	}
	gw = (int)(max_x - min_x) + 1;
	gh = (int)(max_z - min_z) + 1;
	free(start);
	free(list);
	doors_open = false;
	npanes = glass_end = 0;
	start = calloc(gw * gh + 1, sizeof(uint32_t));
	if (!start) return false;
	int x0, x1, z0, z1;
	for (uint32_t i = 0; i < n; i++) {
		tri_cells(T + i * 9, &x0, &x1, &z0, &z1);
		for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++) start[z * gw + x + 1]++;
	}
	for (int c = 0; c < gw * gh; c++) start[c + 1] += start[c];
	list = malloc(start[gw * gh] * sizeof(uint32_t));
	uint32_t *fill = malloc(gw * gh * sizeof(uint32_t));
	if (!list || !fill) return false;
	memcpy(fill, start, gw * gh * sizeof(uint32_t));
	for (uint32_t i = 0; i < n; i++) {
		tri_cells(T + i * 9, &x0, &x1, &z0, &z1);
		for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++) list[fill[z * gw + x]++] = i;
	}
	free(fill);
	return true;
}

static void sub(float *r, const float *a, const float *b) { for (int k = 0; k < 3; k++) r[k] = a[k] - b[k]; }
static float dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void cross(float *r, const float *a, const float *b) {
	r[0] = a[1] * b[2] - a[2] * b[1]; r[1] = a[2] * b[0] - a[0] * b[2]; r[2] = a[0] * b[1] - a[1] * b[0];
}

static bool ray_tri(const float *o, const float *d, const float *t, float *dist) {
	float e1[3], e2[3], p[3], s[3], q[3];
	sub(e1, t + 3, t); sub(e2, t + 6, t);
	cross(p, d, e2);
	float det = dot(e1, p);
	if (fabsf(det) < 1e-8f) return false;
	float inv = 1 / det;
	sub(s, o, t);
	float u = dot(s, p) * inv;
	if (u < -1e-4f || u > 1.0001f) return false;
	cross(q, s, e1);
	float v = dot(d, q) * inv;
	if (v < -1e-4f || u + v > 1.0001f) return false;
	*dist = dot(e2, q) * inv;
	return *dist > 1e-4f;
}

// walk the grid cells the ray passes over, nearest first
float world_ray(const float o[3], const float d[3], float max, float *ny) {
	float fx = o[0] - min_x, fz = o[2] - min_z, best = max;
	int x = (int)floorf(fx), z = (int)floorf(fz);
	int sx = d[0] > 0 ? 1 : -1, sz = d[2] > 0 ? 1 : -1;
	float dtx = fabsf(d[0]) > 1e-6f ? fabsf(1 / d[0]) : 1e9f, dtz = fabsf(d[2]) > 1e-6f ? fabsf(1 / d[2]) : 1e9f;
	float tx = fabsf(d[0]) > 1e-6f ? (d[0] > 0 ? x + 1 - fx : fx - x) * dtx : 1e9f;
	float tz = fabsf(d[2]) > 1e-6f ? (d[2] > 0 ? z + 1 - fz : fz - z) * dtz : 1e9f;
	bool plumb = d[0] == 0 && d[2] == 0; // straight down or up: only triangles over or under this spot
	for (;;) {
		if (x >= 0 && x < gw && z >= 0 && z < gh)
			for (uint32_t i = start[z * gw + x]; i < start[z * gw + x + 1]; i++) {
				const float *b = bounds[list[i]];
				if (plumb && (o[0] < b[0] - 0.02f || o[0] > b[3] + 0.02f || o[2] < b[2] - 0.02f || o[2] > b[5] + 0.02f)) continue;
				if (SKIP(list[i])) continue;
				const float *t = T + list[i] * 9;
				float dist;
				if (ray_tri(o, d, t, &dist) && dist < best) {
					best = dist;
					last_tri = list[i];
					if (ny) {
						float e1[3], e2[3], n[3];
						sub(e1, t + 3, t); sub(e2, t + 6, t); cross(n, e1, e2);
						*ny = fabsf(n[1]) / (sqrtf(dot(n, n)) + 1e-12f);
					}
				}
			}
		float next = tx < tz ? tx : tz;
		if (best <= next || next >= max) return best;
		if (tx < tz) { x += sx; tx += dtx; } else { z += sz; tz += dtz; }
	}
}

// highest walkable surface from a little above the feet downward
bool world_ground(const float feet[3], float *y) {
	float o[3] = {feet[0], feet[1] + STEP_UP, feet[2]}, down[3] = {0, -1, 0};
	for (int tries = 0; tries < 6; tries++) {
		float ny = 0, t = world_ray(o, down, 12, &ny);
		if (t >= 12) return false;
		if (ny > 0.6f) { *y = o[1] - t; return true; }
		o[1] -= t + 0.002f; // too steep to stand on: look below it
	}
	return false;
}

// closest point on a triangle (Ericson, Real-Time Collision Detection 5.1.5)
static void closest(const float *p, const float *a, const float *b, const float *c, float *out) {
	float ab[3], ac[3], ap[3], bp[3], cp[3];
	sub(ab, b, a); sub(ac, c, a); sub(ap, p, a);
	float d1 = dot(ab, ap), d2 = dot(ac, ap);
	if (d1 <= 0 && d2 <= 0) { memcpy(out, a, 12); return; }
	sub(bp, p, b);
	float d3 = dot(ab, bp), d4 = dot(ac, bp);
	if (d3 >= 0 && d4 <= d3) { memcpy(out, b, 12); return; }
	float vc = d1 * d4 - d3 * d2;
	if (vc <= 0 && d1 >= 0 && d3 <= 0) { float v = d1 / (d1 - d3); for (int k = 0; k < 3; k++) out[k] = a[k] + v * ab[k]; return; }
	sub(cp, p, c);
	float d5 = dot(ab, cp), d6 = dot(ac, cp);
	if (d6 >= 0 && d5 <= d6) { memcpy(out, c, 12); return; }
	float vb = d5 * d2 - d1 * d6;
	if (vb <= 0 && d2 >= 0 && d6 <= 0) { float w = d2 / (d2 - d6); for (int k = 0; k < 3; k++) out[k] = a[k] + w * ac[k]; return; }
	float va = d3 * d6 - d5 * d4;
	if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) {
		float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
		for (int k = 0; k < 3; k++) out[k] = b[k] + w * (c[k] - b[k]);
		return;
	}
	float den = 1 / (va + vb + vc), v = vb * den, w = vc * den;
	for (int k = 0; k < 3; k++) out[k] = a[k] + ab[k] * v + ac[k] * w;
}

// push the body sideways out of walls; it is three spheres stacked above step height
static void push_out(float *feet) {
	static const float heights[3] = {0.71f, 1.1f, 1.45f};
	for (int h = 0; h < 3; h++) {
		int x0 = clampi((int)floorf(feet[0] - RADIUS - min_x), 0, gw - 1), x1 = clampi((int)floorf(feet[0] + RADIUS - min_x), 0, gw - 1);
		int z0 = clampi((int)floorf(feet[2] - RADIUS - min_z), 0, gh - 1), z1 = clampi((int)floorf(feet[2] + RADIUS - min_z), 0, gh - 1);
		for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++)
			for (uint32_t i = start[z * gw + x]; i < start[z * gw + x + 1]; i++) {
				const float *b = bounds[list[i]];
				float y = feet[1] + heights[h];
				if (b[1] > y + RADIUS || b[4] < y - RADIUS || b[0] > feet[0] + RADIUS || b[3] < feet[0] - RADIUS ||
				    b[2] > feet[2] + RADIUS || b[5] < feet[2] - RADIUS) continue;
				if (SKIP(list[i])) continue;
				const float *t = T + list[i] * 9;
				float c[3] = {feet[0], feet[1] + heights[h], feet[2]}, q[3], d[3];
				closest(c, t, t + 3, t + 6, q);
				sub(d, c, q);
				if (dot(d, d) >= RADIUS * RADIUS) continue;
				float flat = sqrtf(d[0] * d[0] + d[2] * d[2]);
				if (flat < 1e-5f) continue; // floor or ceiling straight above or below
				float push = sqrtf(RADIUS * RADIUS - d[1] * d[1]) - flat;
				feet[0] += d[0] / flat * push;
				feet[2] += d[2] / flat * push;
			}
	}
}

void world_move(float feet[3], float dx, float dz) {
	int steps = (int)(sqrtf(dx * dx + dz * dz) / 0.1f) + 1;
	for (int s = 0; s < steps; s++) {
		float old_x = feet[0], old_z = feet[2], ground;
		feet[0] += dx / steps;
		feet[2] += dz / steps;
		push_out(feet);
		push_out(feet);
		if (!world_ground(feet, &ground)) { feet[0] = old_x; feet[2] = old_z; } // never walk off the map
	}
}

void world_fall(float feet[3], float *vy, float dt) {
	float ground;
	if (!world_ground(feet, &ground)) { *vy = 0; return; }
	if (*vy > 0) { // on the way up from a jump: stop at a ceiling
		float o[3] = {feet[0], feet[1] + 1.7f, feet[2]}, up[3] = {0, 1, 0}, rise = *vy * dt;
		if (world_ray(o, up, rise + 0.1f, 0) < rise + 0.1f) { *vy = 0; return; }
		feet[1] += rise;
		*vy -= GRAVITY * dt;
		return;
	}
	if (ground >= feet[1] - 0.05f) { feet[1] = ground; *vy = 0; return; }
	*vy -= GRAVITY * dt;
	feet[1] += *vy * dt;
	if (feet[1] < ground) { feet[1] = ground; *vy = 0; }
}

bool world_grounded(const float feet[3]) {
	float ground;
	return world_ground(feet, &ground) && feet[1] - ground < 0.06f;
}

// for auto-hop: something low is in the way (dx, dz is a unit direction) and there is room over it
bool world_hoppable(const float feet[3], float dx, float dz) {
	float low[3] = {feet[0], feet[1] + 0.6f, feet[2]}, high[3] = {feet[0], feet[1] + 1.7f, feet[2]}, d[3] = {dx, 0, dz};
	return world_ray(low, d, 0.7f, 0) < 0.7f && world_ray(high, d, 1.2f, 0) >= 1.2f;
}

// time crawls when you are still and runs at full speed when you walk or turn quickly
float time_scale_target(float walk_speed, float turn_dps) {
	float walk = walk_speed / WALK_SPEED;
	float turn = (turn_dps - 5) / 90; // the first 5 deg/s is hand shake
	float t = fmaxf(walk, turn);
	return t < MIN_TIME ? MIN_TIME : t > 1 ? 1 : t;
}

// ---------------- enemies, bullets, shards ----------------
#define BLEND_ONE 0.12f // seconds to ease into a single held pose
#define SEE_COS 0.72f    // about the edge of the screen
#define MAX_SHARDS 160

typedef struct { bool alive, present, struck; float p[3], yaw, t, cool, vy, side, side_time, blend, appear, warn, leg[2], step[2], from_leg[2]; int clip; uint32_t from; int weapon, hurt, string; float stun, stun_len; bool floating, entering; float in[3], heading; } Enemy; // entering: still behind its portal
#define CLINKS 3 // pieces of each broken enemy that are heard landing
typedef struct { bool live, mine, heard; float p[3], v[3], from[3], life, fade; int by; } Bullet; // fade: trail time left after it stops
typedef struct { float c[3], v[3], axis[3], spin, delay, life; } Piece;
typedef struct { float life, t, pos[3], yaw, at[3], dir[3]; Pose pose; Piece piece[MAX_SHARDS]; float clink[CLINKS], land[CLINKS][3]; int serial; } Burst;

static const Model *M;
static const Spawn *S;
static const Gate *G;
static int nspawn, mode, next_burst;
static Enemy enemy[MAX_SPAWNS];
static int turn_of[MAX_SPAWNS], turns, turn_now; // who comes in which turn
static int level_weapon[MAX_SPAWNS], level_nitems;
static float level_spread[MAX_SPAWNS]; // Enemy spread: 1 is the prefab's
// AIArchetypeSelector, and what the spawner's settings forbid or ask for
enum { AI_OFFENSIVE, AI_BRAWLER, AI_DEFENSIVE, AI_CAMPER, AI_CAMPER_BRAWLER, AI_CAMPER_OFFENSIVE, AI_IDLE };
enum { AI_NO_PICKUP = 1, AI_STAND_SHOOT = 2 };
#define MAX_CAMPS 32
static bool quiet;
static int level_ai[MAX_SPAWNS], level_flags[MAX_SPAWNS], ncamps, camp_of[MAX_SPAWNS];
static float camp[MAX_CAMPS][3];
static float level_pace[MAX_SPAWNS]; // how fast each handles his weapon (the Faithful build uses it)
static struct { int kind, model; float p[3]; } level_item[MAX_ITEMS];
static struct { bool here, used; int model; float p[3]; } secret; // the terminal
static bool gated = true;
static int ride = -1;          // which moving part is the subway train
static float car_lo[3], car_hi[3], car_hinge[2], car_yaw; // its box where it was built (turned by car_yaw), and what it turns about
#define DRIVE_KEYS 9
static float drive_span, drive_key[DRIVE_KEYS][3]; // a vehicle pulling up: x, z and turn still to go (span 0: none)
static bool headshot;          // the last room: only a shot to the head is allowed
static char nohead[48], nothrow[48];
static const char *nag;        // what to say the next time it is asked
static float ride_time;        // game seconds since the level began
#define MAX_SEE 32
static float see[MAX_SEE][6]; // bars: solid to walk into, but the swap aims through them
static int nsee;
static bool through_bars;
static int swap_rule;
static bool again;             // endless: enemies of this level keep coming back
static unsigned mods;
static int kills;
#define MOD(m) HAS(mods, MOD_##m)
#define CHEAT(m) HAS(mods, CHEAT_##m)
static float swap_wait;        // game seconds until it can be used again
static float level_start[3], level_yaw;
#define TRAIL_FADE 0.35f
static Bullet bullet[MAX_BULLETS];
// the last level: five fights, each left by jumping into the crystal core (tools/finale.py)
#define FSTAGES 6  // 0..3 fights, 4 held above the core, 5 the last one, where nothing can hurt you
#define LAST_STAGE (FSTAGES - 1)
#define MAX_FOES 48
static struct { int stage, group, weapon, ai; float p[3], yaw; } ffoe[MAX_FOES];
static struct { float p[3], yaw, pitch, cool; } fspot[FSTAGES];
static struct { int stage, most; float p[3]; } fpoint[24];
static struct { int stage; float p[3], v[3]; } fshot[4];
static int fweapon[FSTAGES], fbelow[FSTAGES][4], nffoe, nfpoint, nfshot;
static char fhint[FSTAGES][40];
static float fcore[4], ftrigger, fwait, fdelay;
static bool finale, ftriggered, fwarp, fsaid;
static int fstage, fgroup, fspawned;
static Spawn fslot[MAX_SPAWNS];
static bool jump_core(const float *eye, const float *fw);
static float core_ahead(const float *eye, const float *fw);
static void finale_enter(int stage);
static float ending = -1, taken = -1, prize[3];
// ^ the ending: seconds since the last enemy broke, since the pyramid was taken, and where it floats
static Burst bursts[MAX_BURSTS];
static float door;
static bool hit, immortal;
static SoundEvent sounds[MAX_SOUNDS];
static int nsounds;
static float centre[MAX_SPAWNS][MAX_SHARDS][3]; // of each piece of an arriving enemy

static float unit01(float x) { return fminf(1, fmaxf(0, x)); }

static void emit(int kind, const float *p) {
	if (nsounds < MAX_SOUNDS) sounds[nsounds++] = (SoundEvent){kind, {p[0], p[1], p[2]}};
}
static void keep_sounds(const SoundEvent *s, int n);
int game_sounds(SoundEvent *out) {
	int n = nsounds;
	keep_sounds(sounds, n);
	memcpy(out, sounds, n * sizeof *out);
	nsounds = 0;
	return n;
}

static float rnd(void) { return rand() / (float)RAND_MAX * 2 - 1; }
static void shatter(Enemy *e, const float *bv, const float *at);
static void keep_burst(Burst *b);
static bool clear_line(const float *a, const float *b);
#define ENDING_WAIT 0.4f // after the last one, let him break first; then the pyramid is there

static bool prize_up(void) { return ending >= ENDING_WAIT && taken < 0; }
// something aimed from "from" along "dir" passes within "near" of the pyramid
static void prize_shot(const float *from, const float *dir, float near) {
	if (!prize_up()) return;
	float d[3] = {prize[0] - from[0], prize[1] - from[1], prize[2] - from[2]};
	float t = dot(d, dir) / sqrtf(dot(dir, dir)), off = dot(d, d) - t * t;
	if (t > 0 && off < near * near && clear_line(from, prize)) taken = 0;
}
static Pose pose_of(const Enemy *e);

// ---------------- things that can be picked up ----------------
typedef struct { bool live, rest, thrown; int kind, ammo; float p[3], v[3], yaw, tilt, spin; int model; bool placed; float safe; } Item; // placed: still as the level put it; safe: just knocked loose
typedef struct { float p[3], v[3], life; } Chip; // what is left of a broken bottle
#define MAX_CHIPS 48
static Item item[MAX_ITEMS];
static Chip chip[MAX_CHIPS];
static Player me;
static float cool, swing_t, held_for;
static int start_with = IT_PISTOL;
static bool struck;
// SimplifiedTimeShifter: doing things lets time run at a set speed for a stretch of game time
#define MAX_SHIFTS 6
static struct { float left, amount; } shift[MAX_SHIFTS];
static void time_shift(float duration, float amount) {
	int low = 0;
	for (int i = 1; i < MAX_SHIFTS; i++) if (shift[i].left < shift[low].left) low = i;
	shift[low].left = duration; shift[low].amount = amount;
}
float game_shift(void) {
	float most = 0;
	for (int i = 0; i < MAX_SHIFTS; i++) if (shift[i].left > 0 && shift[i].amount > most) most = shift[i].amount;
	return most;
}
static bool endless, bouncing = true, flashes = true;
typedef struct { float p[3], life; } Flash; // an enemy's muzzle
#define MAX_FLASHES 4
#define FLASH_TIME 0.3f // seconds of game time, as the game's prefab has it
static Flash flash[MAX_FLASHES];
static int next_flash;

void game_options(bool endless_ammo, bool bounce, bool muzzle) { endless = endless_ammo; bouncing = bounce; flashes = muzzle; }
static void muzzle(const float *p) {
	if (!flashes) return;
	Flash *f = &flash[next_flash++ % MAX_FLASHES];
	*f = (Flash){{p[0], p[1], p[2]}, FLASH_TIME};
}

static bool is_gun(int k) { return k == IT_PISTOL || k == IT_SHOTGUN || k == IT_RIFLE; }
static bool breakable(int k) { return k == IT_BOTTLE || k == IT_VASE || k == IT_PROP; }
static bool club(int k) { return k == IT_BAT || k == IT_CLUB || k == IT_PIPE; }
static bool sharp(int k) { return k == IT_KATANA || club(k); }
#define BAT_HITS 4 // the chunks it loses; after that only the stub is left, and it is thrown
static int rounds(int k) { return k == IT_PISTOL ? 4 + rand() % 2 : k == IT_SHOTGUN ? 2 + rand() % 2 : k == IT_RIFLE ? 10 + rand() % 8 : club(k) ? BAT_HITS : 0; }

static Item *add_item(int kind, int ammo, const float *p) {
	for (int i = 0; i < MAX_ITEMS; i++)
		if (!item[i].live) {
			item[i] = (Item){.live = true, .kind = kind, .ammo = ammo, .p = {p[0], p[1], p[2]}, .yaw = rnd() * 3.14f};
			return &item[i];
		}
	return NULL;
}

// put one down on whatever is under p
static void lay(int kind, const float *p, int model) {
	Item *it = add_item(kind, rounds(kind), p);
	if (!it) return;
	float g;
	it->rest = true;
	it->model = model;
	it->placed = kind == IT_PROP; // its model is posed as in the level: on a shelf, a wall, a desk
	if (!it->placed && world_ground(it->p, &g)) it->p[1] = g;
}

static void smash(Item *it) {
	emit(SND_BREAK, it->p);
	int made = 0;
	for (int i = 0; i < MAX_CHIPS && made < 12; i++)
		if (chip[i].life <= 0) {
			chip[i] = (Chip){{it->p[0], it->p[1], it->p[2]}, {rnd() * 2 + it->v[0] * 0.15f, rnd() + 1.5f, rnd() * 2 + it->v[2] * 0.15f}, 1.2f};
			made++;
		}
	it->live = false;
}

// knock whatever an enemy holds up into the air, towards whoever did it
static void disarm(Enemy *e, const float *toward) {
	if (e->weapon == IT_FIST) return;
	float p[3] = {e->p[0], e->p[1] + 1.35f, e->p[2]};
	float dx = toward[0] - p[0], dz = toward[2] - p[2], d = hypotf(dx, dz) + 1e-6f, away = fminf(3, d * 0.9f);
	Item *it = add_item(e->weapon, rounds(e->weapon), p);
	if (it) { it->v[0] = dx / d * away; it->v[1] = 3.0f; it->v[2] = dz / d * away; it->spin = 7; it->safe = 0.2f; } // the rest of the same volley passes it
	e->weapon = IT_FIST; // fists, until he gets to a gun
}

static void set_clip(Enemy *e, int clip);
static int flinches;
static void flinch(Enemy *e) { set_clip(e, CLIP_STUN + flinches++ % 3); } // StunVariants: the three in turn

static void stagger(Enemy *e, float seconds, const float *from) {
	seconds *= MOD(LONGSTUN) ? 2 : MOD(SHRTSTUN) ? 0.5f : 1;
	e->stun = e->stun_len = seconds;
	flinch(e);
	disarm(e, from);
	e->cool = fmaxf(e->cool, seconds + 0.3f);
}

static bool laying;
static float lay_feet[3], lay_yaw;

// what the next game_reset starts you with
void game_loadout(int start, bool lay_out, const float feet[3], float yaw) {
	start_with = start;
	laying = lay_out;
	memcpy(lay_feet, feet, 12);
	lay_yaw = yaw;
}

// one of everything in an arc in front of where you start
static void lay_out(void) {
	static const int kinds[] = {IT_BOTTLE, IT_SHOTGUN, IT_BAT, IT_PISTOL, IT_KATANA, IT_RIFLE, IT_VASE};
	for (int i = 0; i < 7; i++) {
		float a = lay_yaw + (i - 3) * 0.27f, d[3] = {-sinf(a), 0, -cosf(a)}, o[3] = {lay_feet[0], lay_feet[1] + 0.6f, lay_feet[2]};
		float far = fminf(1.7f, world_ray(o, d, 3, 0) - 0.25f);
		float p[3] = {lay_feet[0] + d[0] * far, lay_feet[1] + 0.3f, lay_feet[2] + d[2] * far};
		lay(kinds[i], p, 0);
	}
}

// which weapons the modifiers let you pick up
static bool may_hold(int kind) {
	return !MOD(KATANA) && !MOD(NOPICKUP) && !(MOD(NOGUNS) && is_gun(kind)) && !(MOD(ONLYGUNS) && !is_gun(kind));
}

const Player *game_player(void) { return &me; }

static Enemy *grabbable(const float *eye, const float *fw);
// what you would take: something you are looking at, or lying just ahead of your feet
int game_target(const float eye[3], const float fw[3]) {
	int best = -1;
	float score = 1e9f, flat = hypotf(fw[0], fw[2]) + 1e-6f;
	for (int i = 0; i < MAX_ITEMS; i++) {
		const Item *it = &item[i];
		if (!it->live || (it->thrown && it->v[1] != 0)) continue;
		float d[3] = {it->p[0] - eye[0], it->p[1] + 0.05f - eye[1], it->p[2] - eye[2]};
		float along = dot(d, fw), off = sqrtf(fmaxf(0, dot(d, d) - along * along));
		float level = hypotf(d[0], d[2]), ahead = (d[0] * fw[0] + d[2] * fw[2]) / (level * flat + 1e-6f);
		float k = 1e9f;
		if (along > 0 && along < 3.2f && off < 0.35f) k = off;
		else if (level < 1.9f && ahead > 0.85f && d[1] < -0.8f) k = 0.4f + (1 - ahead) + level * 0.1f;
		if (k < score) { score = k; best = i; }
	}
	me.target = best < 0 ? -1 : item[best].kind;
	me.aimed = best >= 0 && score < 0.35f;
	const Enemy *e = grabbable(eye, fw); // offered on the bottom screen the same way
	if (e) me.target = e->weapon, me.aimed = true;
	return best;
}

static Enemy *aimed_at(const float *eye, const float *fw, float reach, float wide);
static Enemy *swap_target(const float *eye, const float *fw);
bool game_take(const float eye[3], const float fw[3]) {
	int i = game_target(eye, fw);
	if (i < 0 || hit || !may_hold(item[i].kind)) return false;
	Item *it = &item[i];
	if (me.held != IT_FIST) { // swap: what you had drops where you stand
		float p[3] = {eye[0] + fw[0] * 0.4f, eye[1] - 0.4f, eye[2] + fw[2] * 0.4f};
		Item *old = add_item(me.held, me.ammo, p);
		if (old) old->spin = 3, old->model = me.model;
	}
	me.held = it->kind; me.ammo = it->ammo; me.model = it->model;
	me.raise = 1; me.swing = -1; me.anim = -1; held_for = 0; cool = 0.15f;
	time_shift(0.2f, 0.5f);
	it->live = false;
	emit(SND_PICKUP, eye);
	return true;
}

bool game_secret(const float eye[3], const float fw[3]) {
	if (!secret.here || secret.used || hit) return false;
	float d[3] = {secret.p[0] - eye[0], secret.p[1] + 0.9f - eye[1], secret.p[2] - eye[2]}, t = dot(d, fw);
	float flat = hypotf(d[0], d[2]);
	if (t < 0 || flat > 2.5f || dot(d, d) - t * t > 0.6f * 0.6f) return false;
	secret.used = true;
	return true;
}

// the enemy whose weapon you could take from his hands: wider than a punch, and from just outside his melee range
static Enemy *grabbable(const float *eye, const float *fw) {
	int k = me.held;
	if (hit || MOD(NOTAKEDOWNS) || !(k == IT_FIST || (is_gun(k) && me.ammo <= 0))) return NULL;
	Enemy *e = aimed_at(eye, fw, 2.4f, 0.6f);
	return e && e->weapon != IT_FIST && may_hold(e->weapon) ? e : NULL;
}

bool game_snatch(const float eye[3], const float fw[3]) {
	int k = me.held;
	Enemy *e = grabbable(eye, fw);
	if (!e) return false;
	if (k != IT_FIST) { // the empty gun drops
		float p[3] = {eye[0] + fw[0] * 0.4f, eye[1] - 0.4f, eye[2] + fw[2] * 0.4f};
		add_item(k, me.ammo, p);
	}
	me.held = e->weapon; me.ammo = rounds(e->weapon);
	me.raise = 1; me.swing = -1; me.anim = -1; held_for = 0; cool = 0.15f;
	e->weapon = IT_FIST;
	e->stun = e->stun_len = 1.0f;
	flinch(e);
	time_shift(0.2f, 0.5f);
	emit(SND_PICKUP, eye);
	return true;
}

bool game_throw(const float eye[3], const float fw[3]) {
	if (headshot && game_standing()) { nag = nothrow; return false; }
	if (me.held == IT_FIST || hit || MOD(KATANA)) return false;
	float p[3] = {eye[0] + fw[0] * 0.3f, eye[1] - 0.1f, eye[2] + fw[2] * 0.3f};
	Item *it = add_item(me.held, me.ammo < 0 ? 0 : me.ammo, p);
	if (!it) return false;
	float speed = me.held == IT_KATANA ? 45 : 28;
	for (int k = 0; k < 3; k++) it->v[k] = fw[k] * speed;
	it->v[1] += 0.6f;
	it->thrown = true;
	it->model = me.model;
	it->yaw = atan2f(-fw[0], -fw[2]);
	it->spin = 14;
	me.held = IT_FIST; me.ammo = 0; me.anim = -1;
	me.swing = 0; me.hand = 0; swing_t = 0.25f; struck = true; cool = 0.25f; // the arm follows through
	emit(SND_THROW, eye);
	time_shift(0.05f, 0.5f);
	return true;
}

static void spread(const float *d, float amount, float *out) {
	for (int k = 0; k < 3; k++) out[k] = d[k] + rnd() * amount;
	float len = sqrtf(dot(out, out));
	for (int k = 0; k < 3; k++) out[k] /= len;
}

static void fire(const float *from, const float *dir, float speed, bool mine);

// bullets start a little below the eye and head for whatever the crosshair covers
// after a world_ray that struck something: if it was glass, that pane goes
static bool smash_glass(const float *at) {
	if ((uint32_t)last_tri >= glass_end) return false;
	pane_gone[pane_at(last_tri)] = true;
	emit(SND_SHATTER, at);
	return true;
}

static void player_bullets(const float *eye, const float *fw, int count, float wide) {
	prize_shot(eye, fw, 0.25f + wide * 3);
	float aim_t = world_ray(eye, fw, 30, 0), from[3] = {eye[0], eye[1] - 0.12f, eye[2]}, d[3], w[3];
	for (int k = 0; k < 3; k++) d[k] = eye[k] + fw[k] * aim_t - from[k];
	float len = sqrtf(dot(d, d));
	if (len < 0.01f) return;
	for (int k = 0; k < 3; k++) d[k] /= len;
	for (int i = 0; i < count; i++) {
		spread(d, count > 1 ? wide : 0, w);
		fire(from, w, MY_BULLET, true);
	}
}

// Gun.cs: one shot and its wait; the scripts count these waits in game time
static void shoot(const float *eye, const float *fw) {
	int k = me.held;
	me.anim = 0; me.flash = flashes; me.shot++; me.ammo -= !endless && !CHEAT(AMMO);
	if (k == IT_PISTOL) { emit(SND_SHOT, eye); player_bullets(eye, fw, 1, 0); cool = 0.6f; time_shift(0.05f, 0.2f); }
	if (k == IT_SHOTGUN) { emit(SND_SHOTGUN, eye); player_bullets(eye, fw, MY_PELLETS, 0.07f); cool = 1.0f; time_shift(0.05f, 0.2f); }
	if (k == IT_RIFLE) { emit(SND_RIFLE, eye); player_bullets(eye, fw, 1, 0); cool = 0.08f; time_shift(0.1f, 0.2f); }
}

// an enemy under the crosshair: the nearest one the ray passes through
// how far you can see that way
static float sight(const float *eye, const float *fw, float reach) {
	float o[3] = {eye[0], eye[1], eye[2]}, gone = 0;
	for (int pass = 0; pass < 64 && gone < reach; pass++) {
		float d = world_ray(o, fw, reach - gone, 0), p[3];
		for (int k = 0; k < 3; k++) p[k] = o[k] + fw[k] * d;
		int i = 0;
		while (through_bars && i < nsee && !(p[0] > see[i][0] && p[0] < see[i][3] && p[1] > see[i][1] && p[1] < see[i][4] && p[2] > see[i][2] && p[2] < see[i][5])) i++;
		if (!through_bars || i == nsee || gone + d >= reach) return gone + d;
		for (int k = 0; k < 3; k++) o[k] = p[k] + fw[k] * 0.02f;
		gone += d + 0.02f;
	}
	return reach;
}

// who the swap would take: a generous aim, and through bars
static Enemy *swap_target(const float *eye, const float *fw) {
	through_bars = true;
	Enemy *e = aimed_at(eye, fw, 30, 0.8f);
	through_bars = false;
	return e && !e->entering && e->appear >= 1 ? e : NULL;
}

static Enemy *aimed_at(const float *eye, const float *fw, float reach, float wide) {
	Enemy *near = NULL;
	float flat = fw[0] * fw[0] + fw[2] * fw[2] + 1e-6f, nearest = reach, wall = sight(eye, fw, reach);
	for (int j = 0; j < nspawn; j++) {
		Enemy *e = &enemy[j];
		if (!e->alive || !e->present || e->appear < 1) continue;
		float t = fmaxf(0, ((e->p[0] - eye[0]) * fw[0] + (e->p[2] - eye[2]) * fw[2]) / flat);
		float x = eye[0] + fw[0] * t - e->p[0], y = eye[1] + fw[1] * t - e->p[1], z = eye[2] + fw[2] * t - e->p[2];
		if (t < nearest && t < wall + 0.4f && hypotf(x, z) < wide && y > -0.1f && y < 2.0f) { nearest = t; near = e; }
	}
	return near;
}

static bool aimed_at_prize(const float *eye, const float *fw, float reach) {
	if (!prize_up()) return false;
	float d[3] = {prize[0] - eye[0], prize[1] - eye[1], prize[2] - eye[2]}, t = dot(d, fw);
	return t > 0 && t < reach && dot(d, d) - t * t < 0.5f * 0.5f && clear_line(eye, prize);
}

static void hit_him(Enemy *e, const float *eye, const float *fw) {
	int k = me.held;
	float at[3] = {e->p[0], e->p[1] + 1.35f, e->p[2]}, push[3] = {fw[0], 0, fw[2]};
	emit(k == IT_KATANA ? SND_CUT : SND_THUD, at);
	// SoftPunch: four hits to stun him out instead of two more
	if (sharp(k) || (k == IT_FIST && (quiet || MOD(KILPUNCH) || ++e->hurt >= (MOD(SOFTPUNCH) ? 5 : 3)))) shatter(e, push, at);
	else stagger(e, 2.0f, eye); // StunTime
}

// Katana.cs, SimpleMeleeWeapon.cs, TakedownWeapon.cs: one ray from the crosshair; false if nothing came of it
static bool melee(const float *eye, const float *fw) {
	int k = me.held;
	float reach = k == IT_KATANA ? 3.1f : club(k) ? 3.0f : 2.0f;
	if (k == IT_KATANA) // the blade cuts bullets out of the air
		for (int i = 0; i < MAX_BULLETS; i++) {
			Bullet *b = &bullet[i];
			float d[3] = {b->p[0] - eye[0], b->p[1] - eye[1], b->p[2] - eye[2]}, t = dot(d, fw);
			if (b->live && !b->mine && t > 0 && t < 3.0f && dot(d, d) - t * t < 0.3f * 0.3f) { b->live = false; b->fade = TRAIL_FADE; emit(SND_CUT, b->p); }
		}
	// and anything flying through its way (Katana.cs; lying ones are left, so a swing cannot clear your own floor)
	if (k == IT_KATANA)
		for (int i = 0; i < MAX_ITEMS; i++) {
			Item *it = &item[i];
			float d[3] = {it->p[0] - eye[0], it->p[1] - eye[1], it->p[2] - eye[2]}, t = dot(d, fw);
			if (it->live && !it->rest && t > 0 && t < 3.0f && dot(d, d) - t * t < 0.3f * 0.3f) smash(it);
		}
	Enemy *e = aimed_at(eye, fw, reach, 0.45f);
	if (k == IT_FIST && MOD(NOTAKEDOWNS)) e = NULL;
	bool prize_hit = aimed_at_prize(eye, fw, reach);
	bool window = !e && world_ray(eye, fw, reach, 0) < reach && smash_glass(eye);
	if (k != IT_KATANA && !e && !prize_hit && !window) { // the bat and fists only move when there is something to hit
		if (k == IT_FIST) time_shift(0.01f, 0.2f);
		return false;
	}
	me.anim = 0;
	if (k == IT_KATANA) { cool = 0.15f; emit(SND_SLASH, eye); time_shift(0.1f, 0.5f); }
	if (club(k)) { cool = 0.4f; emit(SND_SWING, eye); time_shift(0.075f, 0.2f); me.ammo -= me.ammo > 0 && !endless && !CHEAT(AMMO); }
	if (k == IT_FIST) {
		me.hand = !me.hand; me.swing = 0; swing_t = 0.28f; cool = 0.1f;
		emit(SND_SWING, eye); time_shift(0.2f, 0.5f);
	}
	if (prize_hit) taken = 0;
	if (e) hit_him(e, eye, fw);
	if ((k == IT_CLUB || k == IT_PIPE) && me.ammo == 0) me.held = IT_FIST, emit(SND_BREAK, eye); // it is used up
	return true;
}

static bool at_a_head(const float *eye, const float *fw) {
	for (int i = 0; i < nspawn; i++) {
		const Enemy *e = &enemy[i];
		float to[3] = {e->p[0] - eye[0], e->p[1] + 1.65f - eye[1], e->p[2] - eye[2]}, t = dot(to, fw);
		if (e->alive && e->present && t > 0 && dot(to, to) - t * t < 0.22f * 0.22f) return true;
	}
	return false;
}

bool game_attack(const float eye[3], const float fw[3]) {
	if (hit || game_hover()) return false;
	if (headshot && game_standing() && !at_a_head(eye, fw)) { nag = nohead; return false; }
	if (finale && fstage == LAST_STAGE && cool <= 0) { // UltraPower: whoever you look at breaks, however far
		Enemy *e = aimed_at(eye, fw, 100, 0.45f);
		if (e) { shatter(e, fw, (float[3]){e->p[0], e->p[1] + 1.25f, e->p[2]}); cool = 0.4f; return true; }
	}
	int k = me.held;
	if (is_gun(k) && (me.ammo < 0 || MOD(NOSHOOT))) return game_throw(eye, fw); // it has clicked: now it goes
	if (cool > 0) return false;
	if (is_gun(k)) {
		held_for = 0;
		if (me.ammo == 0) { emit(SND_EMPTY, eye); me.ammo = -1; cool = 0.25f; return false; }
		shoot(eye, fw);
		return true;
	}
	if (breakable(k) || (k == IT_BAT && me.ammo == 0)) return game_throw(eye, fw); // these have no swing
	return melee(eye, fw);
}

// the button kept down: guns go on firing; a quick tap is always one shot
bool game_hold(float rdt, const float eye[3], const float fw[3]) {
	if (hit || !is_gun(me.held) || MOD(NOSHOOT)) return false;
	held_for += rdt;
	if (held_for < 0.22f || cool > 0 || me.ammo <= 0) return false;
	shoot(eye, fw);
	return true;
}

// waits and swings run on game time, as the game's scripts have them
void game_hands(float dt, const float eye[3], const float fw[3]) {
	(void)eye; (void)fw;
	cool -= dt;
	for (int i = 0; i < MAX_SHIFTS; i++) shift[i].left -= dt;
	if (me.anim >= 0 && (me.anim += dt) > 2) me.anim = -1;
	me.raise = fmaxf(0, me.raise - dt * 5);
	if (me.swing >= 0 && (me.swing += dt / swing_t) >= 1) me.swing = -1;
}

static void update_items(float whole, const float *feet) {
	for (int i = 0; i < MAX_ITEMS; i++)
	for (int steps = 1 + (int)(sqrtf(dot(item[i].v, item[i].v)) * whole / 0.25f), n = 0; n < steps; n++) {
		float dt = whole / steps;
		Item *it = &item[i];
		if (!n) it->safe -= whole;
		if (!it->live || it->rest) continue;
		float speed = sqrtf(dot(it->v, it->v)), travel = speed * dt;
		if (travel > 1e-6f) {
			float d[3] = {it->v[0] / speed, it->v[1] / speed, it->v[2] / speed};
			bool struck = world_ray(it->p, d, travel + 0.08f, 0) < travel + 0.08f;
			if (struck && speed > 3 && smash_glass(it->p)) struck = false; // straight through the window
			if (struck && fabsf(d[1]) < 0.9f) { // a wall
				if (breakable(it->kind) && speed > 3) { smash(it); continue; }
				if (speed > 3) emit(SND_CLANK, it->p);
				it->v[0] *= -0.15f; it->v[2] *= -0.15f; it->thrown = false;
			}
		}
		for (int k = 0; k < 3; k++) it->p[k] += it->v[k] * dt;
		it->v[1] -= 6 * dt;
		it->tilt += it->spin * dt;
		if (it->thrown && prize_up()) {
			float d[3] = {it->p[0] - prize[0], it->p[1] - prize[1], it->p[2] - prize[2]};
			if (dot(d, d) < 0.5f * 0.5f) taken = 0;
		}
		if (it->thrown)
			for (int j = 0; j < nspawn; j++) {
				Enemy *e = &enemy[j];
				if (!e->alive || !e->present || it->p[1] < e->p[1] || it->p[1] > e->p[1] + 1.9f || hypotf(it->p[0] - e->p[0], it->p[2] - e->p[2]) > 0.4f) continue;
				emit(SND_THUD, it->p);
				if (quiet || sharp(it->kind) || MOD(KILTHROW) || (e->stun > 0 && e->hurt >= 2)) shatter(e, it->v, it->p);
				else { e->hurt += e->stun > 0 || !e->hurt; stagger(e, 2.0f, feet); }
				if (breakable(it->kind)) smash(it);
				else { it->v[0] *= -0.12f; it->v[2] *= -0.12f; it->v[1] = 1.5f; it->thrown = false; }
				break;
			}
		float g;
		if (it->live && it->v[1] < 0 && world_ground(it->p, &g) && it->p[1] <= g + 0.04f) {
			it->p[1] = g;
			if (breakable(it->kind) && speed > 2.5f) { smash(it); continue; }
			if (speed > 2) emit(SND_CLANK, it->p);
			it->rest = true; it->thrown = false; it->tilt = 0;
			it->v[0] = it->v[1] = it->v[2] = 0;
		}
		if (it->p[1] < -30) it->live = false;
	}
	for (int i = 0; i < MAX_CHIPS; i++) {
		Chip *c = &chip[i];
		if (c->life <= 0) continue;
		c->life -= whole;
		for (int k = 0; k < 3; k++) c->p[k] += c->v[k] * whole;
		c->v[1] -= 6 * whole;
	}
}

// where to draw each thing: a move (3x4) for its mesh
int game_items(ItemDraw *out) {
	int n = 0;
	for (int i = 0; i < MAX_ITEMS; i++) {
		const Item *it = &item[i];
		if (!it->live) continue;
		bool stands = (it->kind == IT_BOTTLE || it->kind == IT_VASE) && it->rest;
		// lying: rolled onto its side; flying: tumbling; bottles and vases stand on end
		float yc = cosf(it->yaw), ys = sinf(it->yaw), a = stands ? -1.5708f : it->tilt, c = cosf(a), s = sinf(a);
		float roll = !it->rest || stands || it->kind == IT_PROP ? 0 : 1.5708f, rc = cosf(roll), rs = sinf(roll);
		float up = !it->rest ? 0 : stands ? 0.16f : it->kind == IT_VASE ? 0.15f : 0.03f;
		ItemDraw *d = &out[n++];
		d->kind = it->kind; d->held = false; d->model = it->model;
		if (it->placed) yc = 1, ys = 0;
		float r[12] = {yc * rc + ys * s * rs, -yc * rs + ys * s * rc, ys * c, it->p[0],
		               c * rs, c * rc, -s, it->p[1] + up,
		               -ys * rc + yc * s * rs, ys * rs + yc * s * rc, yc * c, it->p[2]};
		memcpy(d->rows, r, sizeof r);
	}
	for (int i = 0; i < nspawn; i++) {
		const Enemy *e = &enemy[i];
		if (!e->alive || !e->present || e->appear < 1 || e->weapon == IT_FIST) continue;
		Pose p = pose_of(e);
		float h[12], yc = cosf(e->yaw), ys = sinf(e->yaw);
		for (int k = 0; k < 12; k++) h[k] = M->hand[p.a * 12 + k] + (M->hand[p.b * 12 + k] - M->hand[p.a * 12 + k]) * p.mix;
		ItemDraw *d = &out[n++];
		d->kind = e->weapon; d->held = true; d->model = 0;
		for (int k = 0; k < 4; k++) { // hand, then the enemy's turn and place
			float x = h[k], y = h[4 + k], z = h[8 + k];
			d->rows[k] = yc * x + ys * z + (k == 3 ? e->p[0] : 0);
			d->rows[4 + k] = y + (k == 3 ? e->p[1] : 0);
			d->rows[8 + k] = -ys * x + yc * z + (k == 3 ? e->p[2] : 0);
		}
	}
	if (secret.here) {
		ItemDraw *d = &out[n++];
		float r[12] = {1, 0, 0, secret.p[0], 0, 1, 0, secret.p[1], 0, 0, 1, secret.p[2]};
		d->kind = IT_PROP; d->held = false; d->model = secret.model;
		memcpy(d->rows, r, sizeof r);
	}
	return n;
}

// for tests
int game_item_count(int kind) {
	int n = 0;
	for (int i = 0; i < MAX_ITEMS; i++) n += item[i].live && item[i].kind == kind;
	return n;
}
void game_place_item(int kind, const float p[3]) { lay(kind, p, 0); }

void game_init(const Model *model, const Spawn *spawns, int n, const Gate *gate) {
	M = model; S = spawns; G = gate;
	nspawn = n > MAX_SPAWNS ? MAX_SPAWNS : n;
	// the level's waves in order, any with more than MAX_ENEMIES cut into several
	turns = 0;
	for (uint32_t wave = 0; wave < 32; wave++) {
		int in_turn = 0;
		for (int i = 0; i < nspawn; i++) {
			if (S[i].wave != wave) continue;
			if (in_turn == MAX_ENEMIES) turns++, in_turn = 0;
			turn_of[i] = turns;
			in_turn++;
		}
		turns += in_turn > 0;
	}
}

static int weapon_named(const char *w) {
	static const char *const names[IT_COUNT] = {"fist", "pistol", "shotgun", "rifle", "katana", "bat", "bottle", "vase", "club", "pipe", "prop"};
	if (!strcmp(w, "random_gun")) return IT_PISTOL + rand() % 3;
	for (int k = 0; k < IT_COUNT; k++) if (!strcmp(w, names[k])) return k;
	return -1; // something the port has no model for yet
}

#define MAX_LAID (MAX_ITEMS - 16) // leave room for what gets dropped
bool game_level(FILE *f, const float start[3], float yaw, int *give) {
	int nfoes = 0;
	nsee = 0;
	memset(pane_door, 0, sizeof pane_door);
	bool cage = false, later = false;
	char line[128], word[32];
	memset(level_weapon, 0, sizeof level_weapon);
	ncamps = 0;
	ride = -1;
	drive_span = 0; car_lo[0] = car_hi[0] = car_yaw = 0;
	headshot = quiet = false; nag = NULL;
	level_nitems = 0;
	secret.here = secret.used = false;
	*give = IT_FIST;
	long begin = ftell(f);
	for (int glass = 0; glass < 2; glass++) { // twice over: weapons get the room before bottles
		fseek(f, begin, SEEK_SET);
		while (fgets(line, sizeof line, f)) {
			int wave, k;
			float p[3];
			if (ncamps < MAX_CAMPS && sscanf(line, "camp %f %f %f", &p[0], &p[1], &p[2]) == 3) memcpy(camp[ncamps++], p, sizeof p);
			else if (!glass && sscanf(line, "secret %f %f %f %d", &p[0], &p[1], &p[2], &k) == 4) {
				secret.here = true; secret.model = k;
				memcpy(secret.p, p, sizeof p);
			} else if (sscanf(line, "item %31s %f %f %f", word, &p[0], &p[1], &p[2]) == 4) {
				k = weapon_named(word);
				if (k < 0 || (k == IT_BOTTLE || k == IT_VASE) != glass || level_nitems >= MAX_LAID) continue;
				int model = 0;
				sscanf(line, "item %*s %*f %*f %*f %d", &model);
				level_item[level_nitems].kind = k;
				level_item[level_nitems].model = model;
				memcpy(level_item[level_nitems++].p, p, sizeof p);
			} else if (glass) continue;
			else if (!strncmp(line, "scene CageFight", 15)) cage = true;
			else if (sscanf(line, "ride %d", &ride) == 1) continue;
		else if (sscanf(line, "crash %f %f %f %f %f %f %f %f %f", car_hinge, car_hinge + 1, car_lo, car_lo + 1, car_lo + 2, car_hi, car_hi + 1, car_hi + 2, &car_yaw) >= 8) continue;
			else if (!strncmp(line, "drive ", 6)) {
				char *s = line + 6;
				ride = strtol(s, &s, 10);
				drive_span = strtof(s, &s);
				for (int i = 0; i < DRIVE_KEYS * 3; i++) drive_key[0][i] = strtof(s, &s);
			}
			else if (!strncmp(line, "see ", 4)) {
				float *s = see[nsee < MAX_SEE ? nsee : MAX_SEE - 1];
				if (sscanf(line + 4, "%f %f %f %f %f %f", s, s + 1, s + 2, s + 3, s + 4, s + 5) == 6 && nsee < MAX_SEE) nsee++;
			}
			else if (!strncmp(line, "carry ", 6)) {
				int pane, leaf;
				if (sscanf(line + 6, "%d %d", &pane, &leaf) == 2 && pane >= 0 && pane < MAX_PANES) pane_door[pane] = leaf + 1;
			}
			else if (!strncmp(line, "headshot", 8)) headshot = true;
			else if (!strncmp(line, "quiet", 5)) quiet = true; // nobody fights and there is no pyramid
			else if (!strncmp(line, "nohead ", 7)) snprintf(nohead, sizeof nohead, "%.*s", (int)strcspn(line + 7, "\r\n"), line + 7);
			else if (!strncmp(line, "nothrow ", 8)) snprintf(nothrow, sizeof nothrow, "%.*s", (int)strcspn(line + 8, "\r\n"), line + 8);
			else if (!strncmp(line, "gated", 5)) later = true; // doors that open with the second wave
			else if (sscanf(line, "give %31s", word) == 1 && (k = weapon_named(word)) >= 0) *give = k;
			else if (sscanf(line, "enemy %d %31s", &wave, word) == 2 && nfoes < MAX_SPAWNS) {
				k = weapon_named(word);
				float pace = 1, wide = 1;
				int ai = AI_OFFENSIVE, flags = 0;
				sscanf(line, "enemy %*d %*s %*f %*f %*f %*f %f %f %d %d", &pace, &wide, &ai, &flags);
				level_ai[nfoes] = ai; level_flags[nfoes] = flags;
				level_pace[nfoes] = pace;
				level_spread[nfoes] = wide;
				level_weapon[nfoes++] = k < 0 ? IT_FIST : k;
			}
		}
	}
	gated = cage || later;
	memcpy(level_start, start, 12);
	level_yaw = yaw;
	return cage;
}

static int weapon_for(int foes, int i) {
	static const int mixed[8] = {IT_PISTOL, IT_BAT, IT_PISTOL, IT_SHOTGUN, IT_RIFLE, IT_PISTOL, IT_KATANA, IT_FIST};
	if (foes == FOES_LEVEL || headshot) return level_weapon[i];
	return foes == FOES_PISTOLS ? IT_PISTOL : foes == FOES_SHOTGUNS ? IT_SHOTGUN : foes == FOES_RIFLES ? IT_RIFLE
	     : foes == FOES_BATS ? IT_BAT : foes == FOES_MIXED ? mixed[i % 8] : IT_FIST;
}

static bool clear_line(const float *a, const float *b) {
	float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, len = sqrtf(dot(d, d));
	for (int k = 0; k < 3; k++) d[k] /= len;
	see_through = true;
	bool open = world_ray(a, d, len, 0) >= len;
	see_through = false;
	return open;
}

// one enemy as he is when the level begins
static void spawn_enemy(int i) {
	Enemy *e = &enemy[i];
	*e = (Enemy){.alive = true, .present = turn_of[i] == 0, .appear = 1, .blend = 1, .p = {S[i].x, S[i].y, S[i].z}, .yaw = S[i].yaw,
	             .cool = 1.0f + (i % 8) * 0.4f, .weapon = weapon_for(mode, i), .clip = CLIP_IDLE, .leg = {S[i].yaw, S[i].yaw}};
	float g, q[3] = {e->p[0], e->p[1], e->p[2]};
	if (nav_snap(q)) { // off the floor: a little way is just the map's margin, a wall between is a portal
		float a[3] = {q[0], q[1] + 1, q[2]}, b[3] = {e->p[0], q[1] + 1, e->p[2]};
		if (hypotf(q[0] - e->p[0], q[2] - e->p[2]) > 0.6f && !clear_line(a, b)) e->entering = true, memcpy(e->in, q, 12);
		else memcpy(e->p, q, 12);
	}
	if (world_ground(e->p, &g)) e->p[1] = g;
	else e->floating = true; // nothing under him in this cut-down level: he stays where he was put
}

static void recording_reset(void);
void game_reset(int foes) {
	swap_wait = 0; kills = 0; ride_time = 0;
	recording_reset();
	mode = foes;
	memset(enemy, 0, sizeof enemy);
	memset(bullet, 0, sizeof bullet);
	memset(bursts, 0, sizeof bursts);
	memset(item, 0, sizeof item);
	memset(camp_of, -1, sizeof camp_of);
	memset(chip, 0, sizeof chip);
	memset(flash, 0, sizeof flash);
	memset(pane_gone, 0, sizeof pane_gone);
	int held = headshot ? IT_PISTOL : MOD(KATANA) ? IT_KATANA : may_hold(start_with) ? start_with : IT_FIST;
	me = (Player){.held = held, .ammo = rounds(held), .target = -1, .swing = -1, .anim = -1};
	memset(shift, 0, sizeof shift);
	cool = 0; held_for = 0;
	hit = immortal = false;
	turn_now = 0;
	ending = taken = -1;
	nsounds = 0;
	door = 0;
	world_set_doors(false);
	for (int i = 0; i < level_nitems; i++) lay(level_item[i].kind, level_item[i].p, level_item[i].model);
	if (laying) lay_out();
	if (finale) { // after dying, from the fight you had reached
		S = fslot; nspawn = MAX_SPAWNS; turns = 1;
		memset(turn_of, 0, sizeof turn_of);
		ftriggered = false;
		if (mode != FOES_OFF) finale_enter(fstage);
		else fwarp = true;
		return;
	}
	if (mode == FOES_OFF) return;
	for (int i = 0; i < nspawn; i++) spawn_enemy(i);
	if (!nspawn && !quiet) { // a level with nobody in it: the pyramid is just ahead
		ending = 0;
		prize[0] = level_start[0] - sinf(level_yaw) * 1.5f; prize[1] = level_start[1] + 1.1f; prize[2] = level_start[2] - cosf(level_yaw) * 1.5f;
	}
}

// local forward is -z, the same convention as the camera
static void facing(float yaw, float *x, float *z) { *x = -sinf(yaw); *z = -cosf(yaw); }

static float wrap_angle(float a) { return a - 6.2831853f * floorf((a + 3.14159265f) / 6.2831853f); }

#define TURN_RATE 4.0f   // radians a second, in game time
#define STEP_AT 0.4f     // a foot moves once the body has turned this far from it
#define STEP_TIME 0.2f
#define STEP_LIFT 0.12f

static bool loops(int clip) { return clip == CLIP_WALK || clip == CLIP_RUN || clip == CLIP_WALK_AIM || clip == CLIP_RUN_AIM; }

// after thinking: turn at a human speed, and move the feet one at a time so the planted one never slides
static void turn(Enemy *e, float was, float dt) {
	float d = wrap_angle(e->yaw - was), most = TURN_RATE * dt;
	e->yaw = wrap_angle(was + fmaxf(-most, fminf(most, d)));
	if (loops(e->clip)) { // the walk moves the feet itself
		for (int k = 0; k < 2; k++) {
			e->step[k] = 0;
			float to = e->yaw;
			if (e->clip >= CLIP_WALK_AIM) { // the legs go where he is going, forwards or back
				float side = wrap_angle(e->heading - e->yaw);
				if (fabsf(side) > 1.5708f) side = wrap_angle(side + 3.14159265f);
				to = wrap_angle(e->yaw + fminf(1.0f, fmaxf(-1.0f, side)));
			}
			float off = wrap_angle(to - e->leg[k]);
			e->leg[k] = wrap_angle(e->leg[k] + off * fminf(1, dt * 10));
		}
		return;
	}
	float off[2] = {wrap_angle(e->yaw - e->leg[0]), wrap_angle(e->yaw - e->leg[1])};
	if (e->step[0] <= 0 && e->step[1] <= 0) {
		int k = fabsf(off[1]) > fabsf(off[0]);
		if (fabsf(off[k]) > STEP_AT) { e->step[k] = 1e-4f; e->from_leg[k] = e->leg[k]; }
	}
	for (int k = 0; k < 2; k++) {
		if (e->step[k] <= 0) continue;
		e->step[k] += dt / STEP_TIME;
		float s = fminf(1, e->step[k]);
		e->leg[k] = wrap_angle(e->from_leg[k] + wrap_angle(e->yaw - e->from_leg[k]) * s * s * (3 - 2 * s));
		if (s >= 1) e->step[k] = 0;
	}
}

static Pose clip_pose(const Enemy *e) {
	const Clip *c = &M->clip[e->clip];
	if (c->n < 2) return (Pose){c->first, c->first, 0};
	bool loop = loops(e->clip);
	float x = fmaxf(0, e->t / c->length * (loop ? c->n : c->n - 1));
	if (loop) x += fmodf((e - enemy) * 0.618f, 1) * c->n; // each enemy is at a different point in his stride
	if (!loop) x = fminf(x, c->n - 1);
	int k = (int)x;
	int next = loop ? (k + 1) % c->n : clampi(k + 1, 0, c->n - 1);
	return (Pose){c->first + (loop ? k % c->n : k), c->first + next, x - k};
}

// just after a change of animation, ease from the pose that was showing
static Pose frames_of(const Enemy *e) {
	if (e->blend >= 1) return clip_pose(e);
	const Clip *c = &M->clip[e->clip];
	if (loops(e->clip)) { // ease towards wherever in the stride he is
		Pose to = clip_pose(e);
		return (Pose){e->from, to.mix < 0.5f ? to.a : to.b, e->blend};
	}
	return (Pose){e->from, c->first + (c->n < 2 ? 0 : 1), e->blend};
}

static Pose pose_of(const Enemy *e) {
	Pose p = frames_of(e);
	for (int k = 0; k < 2; k++) {
		p.leg[k] = wrap_angle(e->leg[k] - e->yaw);
		p.leg[2 + k] = e->step[k] > 0 ? sinf(fminf(1, e->step[k]) * 3.14159265f) * STEP_LIFT : 0;
	}
	return p;
}

// turn the legs under the body: all of it below the knees, none above the hips (as the shaders do)
static void twist(PoseVtx *a, const float *leg) {
	if (!leg[0] && !leg[1] && !leg[2] && !leg[3]) return;
	float x = a->x * 0.001f, y = a->y * 0.001f, z = a->z * 0.001f;
	float w = fminf(1, fmaxf(0, (1.0f - y) / 0.35f)), right = fminf(1, fmaxf(0, x * 10 + 0.5f));
	float lx = cosf(leg[0]) * x + sinf(leg[0]) * z, lz = cosf(leg[0]) * z - sinf(leg[0]) * x;
	float rx = cosf(leg[1]) * x + sinf(leg[1]) * z, rz = cosf(leg[1]) * z - sinf(leg[1]) * x;
	x += (lx + (rx - lx) * right - x) * w;
	z += (lz + (rz - lz) * right - z) * w;
	y += (leg[2] + (leg[3] - leg[2]) * right) * fminf(1, fmaxf(0, 1 - y * 1.111111f));
	a->x = x * 1000; a->y = y * 1000; a->z = z * 1000;
}

static PoseVtx posed(Pose p, uint32_t v) {
	PoseVtx a = M->pose[(size_t)p.a * M->nv + v], b = M->pose[(size_t)p.b * M->nv + v];
#define MIX(f) a.f = (a.f + (b.f - a.f) * p.mix)
	MIX(x); MIX(y); MIX(z); MIX(nx); MIX(ny); MIX(nz);
#undef MIX
	twist(&a, p.leg);
	return a;
}

// a point given in the enemy's own space, in the world
static void to_world(const float *pos, float yaw, const float *l, float *out) {
	float s = sinf(yaw), c = cosf(yaw);
	out[0] = pos[0] + c * l[0] + s * l[2];
	out[1] = pos[1] + l[1];
	out[2] = pos[2] - s * l[0] + c * l[2];
}

static int shooter; // which enemy is firing
static void fire(const float *from, const float *dir, float speed, bool mine) {
	if (!mine && MOD(FASTBULLETS)) speed *= 1.75f; // GetEnemyBulletSpeedModifier
	for (int i = 0; i < MAX_BULLETS; i++)
		if (!bullet[i].live) {
			bullet[i] = (Bullet){true, mine, false, {from[0], from[1], from[2]}, {dir[0] * speed, dir[1] * speed, dir[2] * speed},
			                     {from[0], from[1], from[2]}, 8, 0, mine ? -1 : shooter};
			return;
		}
}

// one plain pistol shot, whatever you hold (for the stress test and tests)
void game_shoot(const float eye[3], const float fw[3]) {
	if (hit) return;
	emit(SND_SHOT, eye);
	player_bullets(eye, fw, 1, 0);
}

#define BURST_TIME 3.5f // game seconds until every piece has gone
#define CRACK_SPEED 4.0f // how fast the break spreads from where the bullet went in

// the struck body before it comes apart: jolted away from the hit, knees giving, toppling over
typedef struct { float fall_cos, fall_sin, sink, jolt; } Collapse;

static Collapse collapse_at(float t) {
	float k = fminf(t / 0.9f, 1);
	k = k * k * (3 - 2 * k);
	return (Collapse){cosf(0.9f * k), sinf(0.9f * k), 0.45f * k, 1 - expf(-7 * t)};
}

static void collapsed(const Burst *b, const Collapse *k, const float *p, float *out) {
	float dx = p[0] - b->at[0], dy = p[1] - b->at[1], dz = p[2] - b->at[2];
	float near = fmaxf(0, 1 - sqrtf(dx * dx + dy * dy + dz * dz) / 0.9f);
	float h = p[1] - k->sink * fminf(p[1] / 0.9f, 1);
	float along = p[0] * b->dir[0] + p[2] * b->dir[2];
	float moved = along * k->fall_cos + h * k->fall_sin + k->jolt * (0.08f + 0.35f * near * near);
	out[0] = p[0] + b->dir[0] * (moved - along);
	out[1] = fmaxf(h * k->fall_cos - along * k->fall_sin, 0.02f);
	out[2] = p[2] + b->dir[2] * (moved - along);
}

// a direction or offset in the world, as the enemy sees it
static void to_local(float yaw, const float *w, float *l) {
	float s = sinf(yaw), c = cosf(yaw), x = w[0], z = w[2];
	l[0] = c * x - s * z; l[1] = w[1]; l[2] = s * x + c * z;
}

static void piece_centre(Pose pose, uint32_t i, float *l) {
	Range r = M->shard[i];
	float sum[3] = {0, 0, 0};
	for (uint32_t v = r.start; v < r.start + r.count; v++) {
		PoseVtx q = posed(pose, v);
		sum[0] += q.x; sum[1] += q.y; sum[2] += q.z;
	}
	for (int k = 0; k < 3; k++) l[k] = sum[k] / r.count * 0.001f;
}

// seconds of flight until a piece reaches the floor
static float land_time(const Piece *p) {
	return (p->v[1] + sqrtf(fmaxf(0, p->v[1] * p->v[1] + 10 * fmaxf(0, p->c[1] - 0.03f)))) / 5;
}

// after the last one: SUPER ... HOT, over and over, and a pyramid to take

static int word_at(float t) {
	t -= ENDING_WAIT;
	if (t < 0) return 0;
	if (t < 2.65f) return t < 1 ? 1 : t < 1.65f ? 0 : 2; // the first time there is a pause before HOT
	return fmodf(t - 2.65f, 2) < 1 ? 1 : 2;
}

bool game_won(void) { return ending >= 0; } // from the last enemy on, no more story words
int game_ending(void) { return ending < 0 || taken >= 0 ? 0 : word_at(ending); }
float game_taken(void) { return taken; }
const float *game_prize(void) { return prize; } // for tests

bool game_grab(const float feet[3], const float look[3]) {
	if (ending < ENDING_WAIT || taken >= 0) return false;
	float x = prize[0] - feet[0], z = prize[2] - feet[2], d = hypotf(x, z);
	if (d > 1.5f || (d > 0.5f && (x * look[0] + z * look[2]) / (d * (hypotf(look[0], look[2]) + 1e-6f)) < 0.7f)) return false;
	taken = 0;
	return true;
}

#define PRIZE_BREAK 1.2f // seconds its pieces fly
// one lit triangle of the pyramid, turned, moved out by "by" and dropped by "drop"
static Vtx *prize_face(Vtx *v, const float w[3][3]) {
	float e1[3], e2[3], nm[3];
	sub(e1, w[1], w[0]); sub(e2, w[2], w[0]); cross(nm, e1, e2);
	float len = sqrtf(dot(nm, nm)) + 1e-9f;
	// black, with each side lit differently so the shape reads: a thing you can take
	uint8_t g = 10 + 105 * fmaxf(0, 0.75f * nm[0] + 0.55f * nm[1] + 0.37f * nm[2]) / len;
	for (int k = 0; k < 3; k++) *v++ = (Vtx){w[k][0], w[k][1], w[k][2], g, g, g, 255};
	return v;
}

static Vtx *prize_vertices(Vtx *v) {
	if (ending < ENDING_WAIT || taken >= PRIZE_BREAK) return v;
	float a = ending * 1.2f, c = cosf(a), s = sinf(a), bob = 0.05f * sinf(ending * 2.5f);
	for (unsigned n = 0; n + 2 < sizeof PYRAMID / sizeof PYRAMID[0]; n += 3) {
		float w[3][3];
		for (int k = 0; k < 3; k++) {
			const float *m = PYRAMID[n + k];
			w[k][0] = prize[0] + c * m[0] + s * m[2];
			w[k][1] = prize[1] + bob + m[1];
			w[k][2] = prize[2] - s * m[0] + c * m[2];
		}
		if (taken < 0) { v = prize_face(v, w); continue; }
		for (int q = 0; q < 4; q++) { // broken: each side in four, flying apart and falling
			float t[3][3], mid[3] = {0}, out[3];
			for (int k = 0; k < 3; k++)
				for (int x = 0; x < 3; x++) {
					float ab = (w[k][x] + w[(k + 1) % 3][x]) / 2, ca = (w[k][x] + w[(k + 2) % 3][x]) / 2;
					t[k][x] = q < 3 ? (k == 0 ? w[q][x] : k == 1 ? (w[q][x] + w[(q + 1) % 3][x]) / 2 : (w[q][x] + w[(q + 2) % 3][x]) / 2) : (k == 0 ? ab : k == 1 ? (w[1][x] + w[2][x]) / 2 : (w[2][x] + w[0][x]) / 2);
				}
			for (int x = 0; x < 3; x++) mid[x] = (t[0][x] + t[1][x] + t[2][x]) / 3, out[x] = mid[x] - prize[x];
			float len = sqrtf(dot(out, out)) + 1e-6f, shrink = 1 - taken / PRIZE_BREAK;
			for (int k = 0; k < 3; k++) {
				for (int x = 0; x < 3; x++) t[k][x] = mid[x] + (t[k][x] - mid[x]) * shrink + out[x] / len * taken * 1.4f;
				t[k][1] -= 1.5f * taken * taken;
			}
			v = prize_face(v, t);
		}
	}
	return v;
}

// break an enemy into the game's own pieces, spreading out from the point of impact
static void shatter(Enemy *e, const float *bv, const float *at) {
	float back[3] = {e->p[0] - bv[0], e->p[1], e->p[2] - bv[2]}; // it pops up towards whoever broke him
	disarm(e, back);
	e->alive = false;
	kills++;
	emit(SND_SHATTER, at);
	emit(SND_CRUSH, at);
	if (!quiet && !finale && !again && !game_enemies_left() && !hit && ending < 0) {
		ending = 0;
		if (headshot) taken = 0; // no pyramid: the game is over
		immortal = true; // you have won: a bullet still in the air cannot take that back
		prize[0] = e->p[0]; prize[1] = e->p[1] + 1.1f; prize[2] = e->p[2];
	}
	Burst *b = &bursts[next_burst++ % MAX_BURSTS];
	b->life = BURST_TIME;
	b->t = 0;
	b->pose = pose_of(e);
	b->yaw = e->yaw;
	memcpy(b->pos, e->p, 12);
	float rel[3] = {at[0] - e->p[0], at[1] - e->p[1], at[2] - e->p[2]};
	to_local(e->yaw, rel, b->at);
	float flat = hypotf(bv[0], bv[2]) + 1e-6f, wdir[3] = {bv[0] / flat, 0, bv[2] / flat};
	to_local(e->yaw, wdir, b->dir);
	for (uint32_t i = 0; i < M->nshards && i < MAX_SHARDS; i++) {
		float l[3];
		piece_centre(b->pose, i, l);
		Piece *p = &b->piece[i];
		float out[3] = {l[0] - b->at[0], l[1] - b->at[1], l[2] - b->at[2]}, far = sqrtf(dot(out, out)) + 1e-6f;
		float force = fmaxf(0.25f, 1 - far / 1.8f); // hardest near the hit
		p->delay = far / CRACK_SPEED;
		p->life = 1.3f + rnd() * 0.5f;
		Collapse k = collapse_at(p->delay);
		collapsed(b, &k, l, p->c);
		for (int j = 0; j < 3; j++) p->v[j] = out[j] / far * 2.4f * force + b->dir[j] * (4.0f * force + 0.8f) + rnd() * 0.7f;
		p->v[1] += 0.9f;
		float ax = rnd(), ay = rnd(), az = rnd(), n = sqrtf(ax * ax + ay * ay + az * az) + 1e-6f;
		p->axis[0] = ax / n; p->axis[1] = ay / n; p->axis[2] = az / n;
		p->spin = 5 + rnd() * 4;
	}
	for (int k = 0; k < CLINKS; k++) { // three pieces are heard hitting the floor
		const Piece *p = &b->piece[(k * 2 + 1) * M->nshards / (CLINKS * 2) % MAX_SHARDS];
		float t = land_time(p), l[3] = {p->c[0] + p->v[0] * t, 0, p->c[2] + p->v[2] * t};
		b->clink[k] = p->delay + t;
		to_world(b->pos, b->yaw, l, b->land[k]);
	}
	keep_burst(b);
}

bool game_burst(int n, BurstInfo *info) {
	const Burst *b = &bursts[n];
	if (b->life <= 0) return false;
	*info = (BurstInfo){.yaw = b->yaw, .pose = b->pose};
	memcpy(info->pos, b->pos, 12); memcpy(info->at, b->at, 12); memcpy(info->dir, b->dir, 12);
	return true;
}

bool game_shard(int n, uint32_t i, float out[4], float rows[12]) {
	const Burst *b = &bursts[n];
	const Piece *p = &b->piece[i];
	float age = b->t - p->delay;
	if (age >= p->life) return false;
	Collapse k = collapse_at(age > 0 ? p->delay : b->t);
	out[0] = k.fall_cos; out[1] = k.fall_sin; out[2] = k.sink; out[3] = k.jolt;
	memset(rows, 0, 48);
	rows[0] = rows[5] = rows[10] = 1;
	if (age <= 0) return true;
	// broken off: fly, tumble, shrink away
	float shrink = 1 - (age / p->life) * (age / p->life), floor = 0.03f;
	float land = land_time(p), fly = fminf(age, land), slid = fly, up = 0;
	if (bouncing && age > land) { // one hop back off the floor, slower
		float rise = 0.35f * fmaxf(0, 5 * land - p->v[1]), after = fminf(age - land, rise / 2.5f);
		up = rise * after - 2.5f * after * after;
		slid = land + after * 0.5f;
		fly = land + after;
	}
	float move[3] = {p->v[0] * slid, fmaxf(p->v[1] * fminf(age, land) - 2.5f * fminf(age, land) * fminf(age, land), floor - p->c[1]) + up, p->v[2] * slid};
	float x = p->axis[0], y = p->axis[1], z = p->axis[2], cs = cosf(p->spin * fly), sn = sinf(p->spin * fly), t = 1 - cs;
	float R[9] = {t * x * x + cs, t * x * y - sn * z, t * x * z + sn * y,
	              t * x * y + sn * z, t * y * y + cs, t * y * z - sn * x,
	              t * x * z - sn * y, t * y * z + sn * x, t * z * z + cs};
	for (int m = 0; m < 3; m++) {
		for (int j = 0; j < 3; j++) rows[m * 4 + j] = R[m * 3 + j] * shrink;
		rows[m * 4 + 3] = p->c[m] + move[m] - (rows[m * 4] * p->c[0] + rows[m * 4 + 1] * p->c[1] + rows[m * 4 + 2] * p->c[2]);
	}
	return true;
}

// walking between the two sides of the cage goes through the gate
static void goal_for(const Enemy *e, const float *feet, float *gx, float *gz) {
	*gx = feet[0]; *gz = feet[2];
	float dx = G->bx - G->ax, dz = G->bz - G->az, len = hypotf(dx, dz);
	if (len < 0.1f) return;
	dx /= len; dz /= len;
	float nx = -dz, nz = dx;
	float cx = (G->ax + G->bx) / 2, cz = (G->az + G->bz) / 2;
	float mine = (e->p[0] - cx) * nx + (e->p[2] - cz) * nz, yours = (feet[0] - cx) * nx + (feet[2] - cz) * nz;
	if (mine * yours >= 0) return;
	float lateral = fabsf((e->p[0] - cx) * dx + (e->p[2] - cz) * dz), s = mine > 0 ? 1 : -1;
	if (lateral > 0.8f) s *= 1.2f; else s *= -1.2f;
	*gx = cx + nx * s; *gz = cz + nz * s;
}

static void set_clip(Enemy *e, int clip) {
	if (e->clip != clip) {
		Pose now = pose_of(e);
		e->from = now.mix < 0.5f ? now.a : now.b;
		e->blend = 0;
		e->clip = clip; e->t = 0; e->struck = false;
	}
}

// one pull of an enemy's trigger: sideways from the way the body faces, up and down from the arm
static void enemy_fire(Enemy *e, const float *you) {
	float fx, fz;
	facing(e->yaw, &fx, &fz);
	float from[3] = {e->p[0] + fx * 0.55f, e->p[1] + 1.4f, e->p[2] + fz * 0.55f};
	float d[3] = {you[0] - from[0], you[1] - from[1], you[2] - from[2]}, len = sqrtf(dot(d, d)), w[3];
	for (int k = 0; k < 3; k++) d[k] /= len;
	float flat = hypotf(d[0], d[2]);
	d[0] = fx * flat; d[2] = fz * flat;
	if (FOE_AIM_WOBBLE > 0) { // PejAiController: a point inside a sphere of Spread * 0.3, and 0.1 * Spread low
		int i = e - enemy;
		float wide = mode == FOES_LEVEL && level_spread[i] > 0 ? level_spread[i] : 1;
		d[1] -= 0.1f * wide / fmaxf(len, 1);
		spread(d, FOE_AIM_WOBBLE * wide / fmaxf(len, 1), w); memcpy(d, w, sizeof w);
	}
	shooter = e - enemy;
	if (e->weapon == IT_SHOTGUN) {
		for (int n = 0; n < FOE_PELLETS; n++) { spread(d, FOE_PELLET_SPREAD, w); fire(from, w, FOE_BULLET, false); }
		emit(SND_SHOTGUN, from);
	} else if (e->weapon == IT_RIFLE) {
#ifdef FAITHFUL
		spread(d, 0.02f, w);
		fire(from, w, FOE_BULLET, false);
#else
		for (int n = 0; n < 3; n++) { // three in a string
			float at[3];
			spread(d, 0.02f, w);
			for (int k = 0; k < 3; k++) at[k] = from[k] + d[k] * 0.35f * n;
			fire(at, w, FOE_BULLET, false);
		}
#endif
		emit(SND_RIFLE, from);
	} else if (is_gun(e->weapon)) { fire(from, d, FOE_BULLET, false); emit(SND_FOE_SHOT, from); }
	else return;
	muzzle(from);
}

static bool friend_in_way(const Enemy *e, const float *feet) {
	float x = feet[0] - e->p[0], z = feet[2] - e->p[2], len = hypotf(x, z) + 1e-6f;
	for (int j = 0; j < nspawn; j++) {
		const Enemy *o = &enemy[j];
		if (o == e || !o->alive || !o->present || o->entering) continue;
		float ox = o->p[0] - e->p[0], oz = o->p[2] - e->p[2], along = (ox * x + oz * z) / len;
		if (along > 0 && along < len && fabsf(ox * z - oz * x) / len < 0.4f && fabsf(o->p[1] - e->p[1]) < 1.5f) return true;
	}
	return false;
}

static const float *camp_for(const Enemy *e, int i) {
	if (camp_of[i] < 0) {
		float best = 15;
		for (int c = 0; c < ncamps; c++) {
			bool taken = false;
			for (int j = 0; j < nspawn; j++) taken |= camp_of[j] == c;
			float d = hypotf(camp[c][0] - e->p[0], camp[c][2] - e->p[2]);
			if (!taken && d < best && fabsf(camp[c][1] - e->p[1]) < 2) best = d, camp_of[i] = c;
		}
	}
	return camp_of[i] < 0 ? NULL : camp[camp_of[i]];
}

static void think(Enemy *e, int i, float dt, const float *feet, float eye, const float *look) {
	e->t += dt;
	const Clip *cl = &M->clip[e->clip];
	float ease = cl->n < 2 ? BLEND_ONE : cl->length / (loops(e->clip) ? cl->n : cl->n - 1);
	e->blend = fminf(1, e->blend + dt / ease);
	if (!e->floating) world_fall(e->p, &e->vy, dt);
	if (e->p[1] < S[i].y - 6) { // dropped through a hole: back where he started, out of nobody's reach
		e->p[0] = S[i].x; e->p[1] = S[i].y; e->p[2] = S[i].z; e->vy = 0; e->floating = true;
	}
	if (e->appear < 1) return; // still arriving
	if (e->entering) { // walks in through the portal, which only lets his side through
		float x = e->in[0] - e->p[0], z = e->in[2] - e->p[2], d = hypotf(x, z), step = 1.1f * dt;
		if (d <= step) e->entering = false, step = d;
		if (d > 1e-4f) e->p[0] += x / d * step, e->p[2] += z / d * step, e->yaw = atan2f(-x, -z);
		set_clip(e, CLIP_WALK);
		return;
	}
	if (e->stun > 0) { // reeling: stumbles back and can do nothing
		float was = e->stun;
		e->stun -= dt;
		if (was > e->stun_len - 0.25f) world_move(e->p, sinf(e->yaw) * 1.6f * dt, cosf(e->yaw) * 1.6f * dt);
		if (e->clip < CLIP_STUN || e->t >= M->clip[e->clip].length) set_clip(e, CLIP_IDLE); // flinch, then stand dazed
		return;
	}
	float dx = feet[0] - e->p[0], dz = feet[2] - e->p[2], dist = hypotf(dx, dz) + 1e-6f;
#ifdef FAITHFUL // PejAiWeapon: WeaponSpeedMultiplier scales both the attack delay and how fast he notices you
	float pace = mode == FOES_LEVEL && level_pace[i] > 0 ? level_pace[i] : 1;
#else
	const float pace = 1;
#endif
	e->cool -= dt * pace;

	float chest[3] = {e->p[0], e->p[1] + 1.35f, e->p[2]}, you[3] = {feet[0], feet[1] + eye - 0.35f, feet[2]};
	bool attacking = (e->clip == CLIP_SHOOT || e->clip == CLIP_PUNCH) && e->t < M->clip[e->clip].length;
	if (attacking) {
		float frac = e->t / M->clip[e->clip].length;
		if (!e->struck) e->yaw = atan2f(-dx, -dz); // still taking aim: turn() keeps this to a human speed
		if (!e->struck && frac > (e->clip == CLIP_PUNCH ? 0.4f : 0.2f)) {
			e->struck = true;
			if (e->clip == CLIP_PUNCH) {
				if (dist < fmaxf(sharp(e->weapon) ? 1.8f : 1.5f, FOE_MELEE) && !CHEAT(GOD)) hit = true;
			} else {
				enemy_fire(e, you);
			}
		}
		return;
	}

	int ai = AI_OFFENSIVE, flags = 0;
#ifdef FAITHFUL
	if (mode == FOES_LEVEL) ai = level_ai[i], flags = level_flags[i];
	if (ai == AI_IDLE) { // StandStillAction: watches you, and that is all he ever does
		e->yaw = atan2f(-dx, -dz);
		set_clip(e, CLIP_IDLE);
		return;
	}
#endif
	Item *want = NULL;
	if (e->weapon == IT_FIST && !(flags & AI_NO_PICKUP)) {
		// who goes for what: a brawler only for a melee weapon at his feet, campers and the careful for anything
		bool brawler = ai == AI_BRAWLER || ai == AI_CAMPER_BRAWLER;
		float nearest = brawler ? (dist > 1.5f ? 1.5f : 0) : ai == AI_DEFENSIVE || ai == AI_CAMPER ? 12 : dist;
		for (int n = 0; n < MAX_ITEMS; n++) {
			Item *it = &item[n];
			if (!it->live || !(is_gun(it->kind) || club(it->kind)) || (brawler && is_gun(it->kind)) || dot(it->v, it->v) > 9 || fabsf(it->p[1] - e->p[1]) > 1.2f) continue;
			float d = hypotf(it->p[0] - e->p[0], it->p[2] - e->p[2]);
			if (d < nearest) { nearest = d; want = it; }
		}
		if (want && nearest < 0.6f) { // his again
			e->weapon = want->kind; want->live = false; e->cool = fmaxf(e->cool, 0.5f);
			want = NULL;
		}
	}
	bool sight = clear_line(chest, you), ranged = is_gun(e->weapon);
	float reach = e->weapon == IT_SHOTGUN ? 4.0f : e->weapon == IT_RIFLE ? 6.0f : ranged ? 5.0f : e->weapon == IT_KATANA ? 1.4f : sharp(e->weapon) ? 1.3f : 1.1f;
	if (!ranged) reach = fmaxf(reach, FOE_MELEE);
#ifdef FAITHFUL
	bool post = ranged && !want && (ai == AI_CAMPER || ai == AI_CAMPER_OFFENSIVE);
	if (post) { // to his post first, and he does not leave it
		const float *c = camp_for(e, i);
		if (c && hypotf(c[0] - e->p[0], c[2] - e->p[2]) > 0.3f) {
			float x = c[0] - e->p[0], z = c[2] - e->p[2], d = hypotf(x, z), step = fminf(d, FOE_RUN * dt), ox = e->p[0], oz = e->p[2];
			world_move(e->p, x / d * step, z / d * step);
			if (hypotf(e->p[0] - ox, e->p[2] - oz) > step * 0.4f) { e->yaw = atan2f(-x, -z); set_clip(e, CLIP_RUN); return; }
		}
	}
	if (ranged && !want) { // aims, fires as often as the gun allows, and keeps coming until he is near enough
		if (!sight || dist > FOE_SIGHT) e->warn = 0;
		else {
			bool facing_you = fabsf(wrap_angle(atan2f(-dx, -dz) - e->yaw)) < 0.25f;
			e->yaw = atan2f(-dx, -dz);
			e->warn = fminf(FOE_ALERT, e->warn + dt * pace);
			if (e->cool <= 0 && facing_you && e->warn >= FOE_ALERT && !friend_in_way(e, feet)) {
				enemy_fire(e, you);
				e->cool = e->weapon == IT_SHOTGUN ? FOE_SHOTGUN_WAIT : FOE_PISTOL_WAIT;
				if (e->weapon == IT_RIFLE) {
					e->string = (e->string + 1) % FOE_RIFLE_STRING;
					e->cool = e->string ? FOE_RIFLE_WAIT : FOE_RIFLE_REST;
				}
			}
			if (ai == AI_DEFENSIVE && dist < 5) world_move(e->p, -dx / dist * FOE_RUN * dt, -dz / dist * FOE_RUN * dt);
			if (post || (flags & AI_STAND_SHOOT) || dist <= FOE_KEEP) { set_clip(e, CLIP_AIM); return; }
		}
		if (post) { set_clip(e, CLIP_IDLE); return; } // waits there for you to show yourself
	}
	// an unarmed camper or defender will not rush you while you are looking at him
	if (!ranged && !want && (ai == AI_DEFENSIVE || ai == AI_CAMPER) && sight && dist < 4 && dist > 1.2f &&
	    -(dx * look[0] + dz * look[2]) / (dist * (hypotf(look[0], look[2]) + 1e-6f)) > SEE_COS) {
		e->yaw = atan2f(-dx, -dz);
		if (dist < 2) world_move(e->p, -dx / dist * FOE_WALK * dt, -dz / dist * FOE_WALK * dt);
		set_clip(e, CLIP_IDLE);
		return;
	}
	if (ranged) reach = -1; // the standing-still shooting below is the 3DS version's
#endif

	if (!want && dist <= reach && sight) {
		bool facing_you = fabsf(wrap_angle(atan2f(-dx, -dz) - e->yaw)) < 0.25f; // not before he has turned round
		e->yaw = atan2f(-dx, -dz);
		// someone behind you takes a moment before they fire
		float seen = -(dx * look[0] + dz * look[2]) / (dist * (hypotf(look[0], look[2]) + 1e-6f));
		if (seen > SEE_COS) e->warn = FOE_ALERT;
		else if (e->cool <= 0) e->warn = fminf(FOE_ALERT, e->warn + dt * pace); // on top of the usual pause
		if (e->cool <= 0 && facing_you && (!ranged || (e->warn >= FOE_ALERT && !friend_in_way(e, feet)))) {
			set_clip(e, ranged ? CLIP_SHOOT : CLIP_PUNCH);
			e->t = 0; e->struck = false;
			e->cool = M->clip[e->clip].length + (!ranged ? 0.5f : e->weapon == IT_PISTOL ? 2.0f : 2.8f);
			e->warn = 0;
		} else set_clip(e, ranged ? CLIP_AIM : CLIP_IDLE);
		return;
	}

#ifdef FAITHFUL
	bool keep_aim = ranged && !want && sight && dist <= FOE_SIGHT; // walks and aims at once
#else
	bool keep_aim = false;
	e->warn = 0;
#endif
	float gx, gz;
	goal_for(e, want ? want->p : feet, &gx, &gz);
	if (!want) nav_next(e->p, &gx, &gz); // round the walls, the way the game's floor map goes
	float tx = gx - e->p[0], tz = gz - e->p[2], tl = hypotf(tx, tz) + 1e-6f;
	tx /= tl; tz /= tl;
	if (e->side_time > 0) { // walking round something
		e->side_time -= dt;
		float c = 0.26f, s = 0.97f * e->side, nx = tx * c - tz * s, nz = tx * s + tz * c;
		tx = nx; tz = nz;
	}
	bool run = dist > 3;
	float speed = run ? FOE_RUN : FOE_WALK, ox = e->p[0], oz = e->p[2];
	world_move(e->p, tx * speed * dt, tz * speed * dt);
	if (hypotf(e->p[0] - ox, e->p[2] - oz) < speed * dt * 0.4f && e->side_time <= 0) {
		e->side = i & 1 ? 1 : -1;
		e->side_time = 0.7f;
	}
	for (int j = 0; j < nspawn; j++) { // do not stand inside each other
		float ax = e->p[0] - enemy[j].p[0], az = e->p[2] - enemy[j].p[2], d = hypotf(ax, az);
		if (j != i && enemy[j].alive && enemy[j].present && d < 0.6f && d > 1e-3f) world_move(e->p, ax / d * (0.6f - d), az / d * (0.6f - d));
	}
	if (!keep_aim) e->yaw = atan2f(-tx, -tz);
	e->heading = atan2f(-tx, -tz);
	if (keep_aim) set_clip(e, run ? CLIP_RUN_AIM : CLIP_WALK_AIM);
	else set_clip(e, run ? CLIP_RUN : CLIP_WALK);
}

static void bring_next_turn(void) {
	turn_now++;
	for (int i = 0; i < nspawn; i++)
		if (turn_of[i] == turn_now) {
			enemy[i].present = true; enemy[i].appear = 0;
			for (uint32_t n = 0; n < M->nshards && n < MAX_SHARDS; n++) piece_centre(pose_of(&enemy[i]), n, centre[i][n]);
		}
	float mid[3] = {0, 0, 0}; // one arrival sound, from the middle of the newcomers
	int count = 0;
	for (int i = 0; i < nspawn; i++)
		if (turn_of[i] == turn_now) { for (int k = 0; k < 3; k++) mid[k] += enemy[i].p[k]; count++; }
	if (!count) return;
	for (int k = 0; k < 3; k++) mid[k] /= count;
	emit(SND_SPAWN, mid);
}

// pieces fly in from below and outward, feet first, white until they have settled
bool game_assemble(int i, uint32_t n, float *white, float rows[12]) {
	const float *c = centre[i][n];
	float here = 0.22f + 0.55f * c[1] / 1.9f + 0.05f * ((n * 37 % 11) / 11.0f); // when this height fills
	float k = unit01((enemy[i].appear - (here - 0.22f)) / 0.22f);
	if (k <= 0) return false;
	*white = unit01(1 - (enemy[i].appear - here) / 0.18f);
	float away = (1 - k) * (1 - k), len = hypotf(c[0], c[2]) + 0.05f, spin = away * (n & 1 ? 5 : -5);
	float off[3] = {c[0] / len * 0.55f * away, (0.25f + 0.3f * (n * 13 % 7) / 7.0f) * away, c[2] / len * 0.55f * away};
	float s = sinf(spin), co = cosf(spin);
	const float turn[9] = {co, 0, s, 0, 1, 0, -s, 0, co};
	for (int r = 0; r < 3; r++) { // turn about the piece's own centre, then move it
		for (int j = 0; j < 3; j++) rows[r * 4 + j] = turn[r * 3 + j];
		rows[r * 4 + 3] = c[r] + off[r] - (turn[r * 3] * c[0] + turn[r * 3 + 1] * c[1] + turn[r * 3 + 2] * c[2]);
	}
	return true;
}

void game_stress(void) {
	if (turn_now + 1 < turns) bring_next_turn();
	immortal = true;
}

void game_rules(bool endless_waves, unsigned with) { again = endless_waves; mods = with; }
int game_kills(void) { return kills; }
void game_swap_rule(int rule) { swap_rule = rule; }
bool game_swap_ready(void) {
	if (hit || swap_wait > 0) return false;
	if (headshot) return false;
	if (finale) return fstage < LAST_STAGE && !(fstage == 0 && !ftriggered); // the only way through it
	return swap_rule == 1 && !quiet;
}

// PlayerActions.Possess: you stand where he stood and look as he looked; the body you leave breaks.
// TeleportPower.cooldownTime is 3 seconds.
bool game_swap(float feet[3], const float eye[3], const float fw[3], float *yaw) {
	if (!game_swap_ready()) return false;
	if (finale && jump_core(eye, fw)) return true;
	if (finale && (fstage >= 4 || (fstage == 0 && !ftriggered))) return false;
	Enemy *e = swap_target(eye, fw);
	if (!e) return false;
	float mine[3] = {feet[0], feet[1], feet[2]}, my_yaw = atan2f(-fw[0], -fw[2]);
	// PlayerActions.Possess: your weapon goes with the body you leave, and his leaves your new hands at once, empty
	int his = e->weapon, kept = me.held;
	if (!MOD(KATANA)) {
		e->weapon = is_gun(kept) || sharp(kept) ? kept : IT_FIST; // anything else breaks
		me.held = IT_FIST; me.ammo = 0; me.anim = -1;
	}
	float above = eye[1] - feet[1];
	memcpy(feet, e->p, 12);
	*yaw = e->yaw;
	memcpy(e->p, mine, 12);
	e->yaw = my_yaw; e->vy = 0; e->floating = false;
	float away[3] = {mine[0] - feet[0], 0, mine[2] - feet[2]}, chest[3] = {mine[0], mine[1] + 1.1f, mine[2]};
	shatter(e, away, chest); // the body left behind breaks, and counts
	swap_wait = 3;
	emit(SND_PICKUP, feet);
	if (!MOD(KATANA) && his != IT_FIST) {
		float from[3] = {feet[0], feet[1] + above, feet[2]}, ahead[3] = {-sinf(*yaw), 0, -cosf(*yaw)};
		me.held = his; me.model = 0;
		game_throw(from, ahead);
	}
	return true;
}

// TeleportPower.GetEnemy: what a swap would take right now, and where your sight meets it
int game_swap_aim(const float eye[3], const float fw[3], float at[3], float body[3]) {
	if (!game_swap_ready()) return 0;
	float t = finale ? core_ahead(eye, fw) : -1;
	if (t >= 0) {
		for (int k = 0; k < 3; k++) at[k] = eye[k] + fw[k] * t, body[k] = fcore[k];
		return 2;
	}
	if (finale && (fstage >= 4 || (fstage == 0 && !ftriggered))) return 0;
	Enemy *e = swap_target(eye, fw);
	if (!e) return 0;
	t = fmaxf(0, (e->p[0] - eye[0]) * fw[0] + (e->p[1] + 1.2f - eye[1]) * fw[1] + (e->p[2] - eye[2]) * fw[2]);
	for (int k = 0; k < 3; k++) at[k] = eye[k] + fw[k] * t;
	memcpy(body, e->p, 12);
	body[1] += 1.2f;
	return 1;
}

bool game_break(int i, const float from[3]) {
	Enemy *e = &enemy[i];
	if (i >= nspawn || !e->alive || !e->present) return false;
	float v[3] = {e->p[0] - from[0], 0, e->p[2] - from[2]}, at[3] = {e->p[0], e->p[1] + 1.25f, e->p[2]};
	shatter(e, v, at);
	return true;
}

// one more enemy for the last level, in any free place, arriving as pieces
static bool finale_add(int weapon, int ai, const float *p, float yaw) {
	int i = 0;
	while (i < MAX_SPAWNS && enemy[i].alive) i++;
	if (i == MAX_SPAWNS || game_standing() >= MAX_ENEMIES) return false;
	fslot[i] = (Spawn){0, p[0], p[1], p[2], yaw};
	level_weapon[i] = weapon; level_ai[i] = ai; level_flags[i] = 0; level_pace[i] = level_spread[i] = 1;
	camp_of[i] = -1; turn_of[i] = 0;
	spawn_enemy(i);
	enemy[i].appear = 0;
	for (uint32_t n = 0; n < M->nshards && n < MAX_SHARDS; n++) piece_centre(pose_of(&enemy[i]), n, centre[i][n]);
	emit(SND_SPAWN, p);
	return true;
}

// the next scripted group, once few enough stand and there is room for all of it
static void finale_groups(void) {
	int size = 0;
	for (int i = 0; i < nffoe; i++) size += ffoe[i].stage == fstage && ffoe[i].group == fgroup;
	if (!size || game_standing() + size > MAX_ENEMIES || (fbelow[fstage][fgroup] && game_standing() >= fbelow[fstage][fgroup])) return;
	for (int i = 0; i < nffoe; i++)
		if (ffoe[i].stage == fstage && ffoe[i].group == fgroup) finale_add(ffoe[i].weapon, ffoe[i].ai, ffoe[i].p, ffoe[i].yaw);
	fgroup++;
}

static bool finale_more(void) { // any scripted group still to come
	for (int i = 0; i < nffoe; i++)
		if (ffoe[i].stage == fstage && ffoe[i].group >= fgroup) return true;
	return false;
}

static void finale_enter(int stage) {
	fstage = stage;
	if (stage < LAST_STAGE) { // PejAiManager.KillAllEnemies on the way through the core
		memset(enemy, 0, sizeof enemy);
		memset(bullet, 0, sizeof bullet);
	}
	if (stage) me.held = IT_FIST, me.ammo = 0;
	fgroup = stage == LAST_STAGE; // the enemies seen from above are still there
	fwait = 0; fspawned = 0; fsaid = false;
	fdelay = stage == LAST_STAGE ? 0.5f : 0;
	swap_wait = fspot[stage].cool;
	immortal = stage >= 4;
	fwarp = true;
	if (stage && stage < LAST_STAGE) finale_groups();
	for (int i = 0, k = 0; i < nfshot && k < MAX_BULLETS; i++) { // shots the script fires as you land
		if (fshot[i].stage != stage) continue;
		bullet[k] = (Bullet){.live = true, .by = -1, .life = 8};
		memcpy(bullet[k].p, fshot[i].p, 12); memcpy(bullet[k].from, fshot[i].p, 12); memcpy(bullet[k++].v, fshot[i].v, 12);
	}
}

// aiming at the core with nothing in the way: jump into it
// how far along the sight the core is met, with nothing in the way, or -1
static float core_ahead(const float *eye, const float *fw) {
	if (!finale || fstage >= LAST_STAGE || (fstage == 0 && !ftriggered)) return -1;
	float to[3] = {fcore[0] - eye[0], fcore[1] - eye[1], fcore[2] - eye[2]}, along = dot(to, fw), off = dot(to, to) - along * along;
	if (along <= 0 || off > fcore[3] * fcore[3]) return -1;
	float reach = along - sqrtf(fcore[3] * fcore[3] - off) - 0.2f;
	float hit = reach > 0 ? world_ray(eye, fw, reach, 0) : reach;
	if (hit < reach) { // the pyramid's corners stick out of that ball, and they are the core too
		float d[3] = {eye[0] + fw[0] * hit - fcore[0], eye[1] + fw[1] * hit - fcore[1], eye[2] + fw[2] * hit - fcore[2]};
		if (fmaxf(fabsf(d[0]), fmaxf(fabsf(d[1]), fabsf(d[2]))) > fcore[3] + 0.1f) return -1;
		reach = hit;
	}
	return fmaxf(0, reach);
}

// aiming at the core: jump into it
static bool jump_core(const float *eye, const float *fw) {
	if (core_ahead(eye, fw) < 0) return false;
	finale_enter(fstage + 1);
	emit(SND_PICKUP, eye);
	return true;
}

static void finale_update(float dt, const float *feet) {
	if (fstage == 0 && !ftriggered) {
		if (feet[2] < ftrigger) return;
		ftriggered = true;
	}
	if (fstage == 4 || taken >= 0) return;
	if (fdelay > 0) { fdelay -= dt; return; }
	finale_groups();
	if (finale_more()) return;
	if (fstage == LAST_STAGE) {
		if (!game_standing()) taken = 0, memcpy(prize, fcore, 12); // UltraKillEnd: on to what comes next
		return;
	}
	// then the spawner: it never runs out, so the only way on is the core
	int most = 0, points = 0, choice[24];
	for (int i = 0; i < nfpoint; i++) {
		if (fpoint[i].stage != fstage) continue;
		most = fpoint[i].most;
		bool clear = hypotf(fpoint[i].p[0] - feet[0], fpoint[i].p[2] - feet[2]) > 8;
		for (int j = 0; j < MAX_SPAWNS && clear; j++)
			clear = !enemy[j].alive || hypotf(fpoint[i].p[0] - enemy[j].p[0], fpoint[i].p[2] - enemy[j].p[2]) > 4;
		if (clear) choice[points++] = i;
	}
	fwait -= dt;
	if (!game_standing()) fwait = 0;
	if (fstage && !fspawned && game_standing() >= 3) return; // the script waits for the room to thin first
	if (!points || fwait > 0 || game_standing() >= most) return;
	const float *p = fpoint[choice[rand() % points]].p;
	if (finale_add(fweapon[fstage], AI_OFFENSIVE, p, atan2f(p[0] - feet[0], p[2] - feet[2]))) fwait = 0.5f, fspawned++;
}

void game_finale(FILE *f) {
	finale = false;
	fstage = nffoe = nfpoint = nfshot = 0;
	memset(fbelow, 0, sizeof fbelow);
	memset(fhint, 0, sizeof fhint);
	if (!f) return;
	char line[96], word[32];
	while (fgets(line, sizeof line, f)) {
		line[strcspn(line, "\r\n")] = 0;
		int k, g, n, ai, used = 0;
		float p[3], v[3], yaw, pitch, cool, speed;
		if (sscanf(line, "core %f %f %f %f", &fcore[0], &fcore[1], &fcore[2], &fcore[3]) == 4) finale = true;
		else if (sscanf(line, "t 0 %f", &ftrigger) == 1) continue;
		else if (sscanf(line, "p %d %f %f %f %f %f %f", &k, &p[0], &p[1], &p[2], &yaw, &pitch, &cool) == 7 && k >= 0 && k < FSTAGES) {
			memcpy(fspot[k].p, p, 12); fspot[k].yaw = yaw; fspot[k].pitch = pitch; fspot[k].cool = cool;
		} else if (sscanf(line, "f %d %d %31s %f %f %f %f %d", &k, &g, word, &p[0], &p[1], &p[2], &yaw, &ai) == 8 && nffoe < MAX_FOES) {
			ffoe[nffoe].stage = k; ffoe[nffoe].group = g; ffoe[nffoe].ai = ai; ffoe[nffoe].yaw = yaw;
			ffoe[nffoe].weapon = weapon_named(word) < 0 ? IT_FIST : weapon_named(word);
			memcpy(ffoe[nffoe++].p, p, 12);
		} else if (sscanf(line, "n %d %d %d", &k, &g, &n) == 3 && k >= 0 && k < FSTAGES && g >= 0 && g < 4) fbelow[k][g] = n;
		else if (sscanf(line, "s %d %d %f %f %f", &k, &n, &p[0], &p[1], &p[2]) == 5 && nfpoint < 24) {
			fpoint[nfpoint].stage = k; fpoint[nfpoint].most = n; memcpy(fpoint[nfpoint++].p, p, 12);
		} else if (sscanf(line, "w %d %31s", &k, word) == 2 && k >= 0 && k < FSTAGES) fweapon[k] = weapon_named(word) < 0 ? IT_FIST : weapon_named(word);
		else if (sscanf(line, "b %d %f %f %f %f %f %f %f", &k, &p[0], &p[1], &p[2], &v[0], &v[1], &v[2], &speed) == 8 && nfshot < 4) {
			fshot[nfshot].stage = k; memcpy(fshot[nfshot].p, p, 12);
			for (int a = 0; a < 3; a++) fshot[nfshot].v[a] = v[a] * speed;
			nfshot++;
		} else if (sscanf(line, "k %d %n", &k, &used) == 1 && used && k >= 0 && k < FSTAGES) {
			snprintf(fhint[k], sizeof fhint[0], "%s", line + used);
			for (char *c = fhint[k]; *c; c++) if (*c == '|') *c = ' ';
		}
	}
	turns = 1;
}

bool game_warp(float eye_pos[3], float *yaw, float *pitch) {
	if (!finale || !fwarp) return false;
	fwarp = false;
	memcpy(eye_pos, fspot[fstage].p, 12);
	*yaw = fspot[fstage].yaw; *pitch = fspot[fstage].pitch;
	return true;
}
int game_core(void) { return finale ? fstage < LAST_STAGE : -1; }

bool game_hover(void) { return finale && fstage == 4; }
int game_phase(void) { return !finale ? -2 : fstage == 0 && !ftriggered ? -1 : fstage; }
const char *game_hint(void) { // once a fight, after your first kill: where to go
	const char *say = nag;
	nag = NULL;
	if (say) return say;
	if (!finale || fsaid || !fhint[fstage][0]) return NULL;
	bool down = false;
	for (int i = 0; i < MAX_BURSTS; i++) down |= bursts[i].life > 0;
	if (!down) return NULL;
	fsaid = true;
	return fhint[fstage];
}

// crashOnCollision (CrashPlayer): the box collider on a vehicle's rigidbody kills while it is still driving.
// CAR_GRACE takes a little off the top of it: at full size only one 20 ms slice of timing gets over the car.
#define CAR_GRACE 0.26f
static bool run_over(const float *feet) {
	if (drive_span <= 0 || ride_time >= drive_span || car_hi[0] <= car_lo[0]) return false;
	float off[3];
	game_ride(off);
	float qx = feet[0] - off[0] - car_hinge[0], qz = feet[2] - off[1] - car_hinge[1], s = sinf(off[2] + car_yaw), c = cosf(off[2] + car_yaw);
	float x = car_hinge[0] + c * qx - s * qz, z = car_hinge[1] + s * qx + c * qz; // where you are, in the car's own frame
	return x > car_lo[0] - RADIUS && x < car_hi[0] + RADIUS && z > car_lo[2] - RADIUS && z < car_hi[2] + RADIUS &&
	       feet[1] < car_hi[1] - CAR_GRACE && feet[1] + 1.7f > car_lo[1];
}

// The subway train runs down whoever is in its way while it moves. The box is the train's own mesh where the level
// was built; the game itself has no such rule. Its pit does have one (killTrigger): going down there kills you.
static bool train_hits(const float *p, float pad) {
	if (ride < 0 || drive_span > 0 || ride_time >= 6.6f) return false;
	float off[3];
	game_ride(off);
	return p[0] > -3.52f - pad && p[0] < -0.51f + pad && p[2] > -106.46f + off[1] - pad && p[2] < -12.27f + off[1] + pad &&
	       p[1] < 0.13f && p[1] + 1.7f > -4;
}
static bool on_the_track(const float *p) {
	return ride >= 0 && drive_span <= 0 && p[0] > -4.15f && p[0] < 0.4f && p[1] < -3.8f && p[2] > -5.1f && p[2] < 22.7f;
}

// Bullet.HandleCollision: two bullets that meet destroy each other, unless one weapon fired both
static bool meet_bullet(const Bullet *b, const float *p, float dt) {
	for (int i = 0; i < MAX_BULLETS; i++) {
		Bullet *o = &bullet[i];
		if (o == b || !o->live || o->mine == b->mine && (o->mine || o->by == b->by)) continue;
		float to[3] = {p[0] - o->p[0], p[1] - o->p[1], p[2] - o->p[2]};
		float t = fminf(1, fmaxf(0, dot(to, o->v) / (dot(o->v, o->v) * dt + 1e-9f))); // along its path this frame
		for (int k = 0; k < 3; k++) to[k] -= o->v[k] * dt * t;
		if (dot(to, to) > 0.12f * 0.12f) continue;
		o->live = false; o->fade = TRAIL_FADE;
		emit(SND_CUT, o->p);
		return true;
	}
	return false;
}

// the first thing lying or flying that this bullet meets within 'seconds'; both have been moving all frame
static Item *item_in_way(const Bullet *b, float dt, float *seconds) {
	Item *first = NULL;
	for (int i = 0; i < MAX_ITEMS; i++) {
		Item *it = &item[i];
		if (!it->live || it->safe > 0) continue;
		float r[3], v[3];
		for (int k = 0; k < 3; k++) {
			float move = it->rest ? 0 : it->v[k];
			r[k] = b->p[k] - it->p[k] + move * dt;
			v[k] = b->v[k] - move;
		}
		float t = fminf(*seconds, fmaxf(0, -dot(r, v) / (dot(v, v) + 1e-9f)));
		for (int k = 0; k < 3; k++) r[k] += v[k] * t;
		if (dot(r, r) < 0.18f * 0.18f) { first = it; *seconds = t; }
	}
	return first;
}

// GunPickup.Shatter and StunEnemiesAround(3)
static void shot_apart(Item *it) {
	float at[3] = {it->p[0], it->p[1], it->p[2]};
	smash(it);
	for (int i = 0; i < nspawn; i++) {
		Enemy *e = &enemy[i];
		float d[3] = {e->p[0] - at[0], e->p[1] + 1 - at[1], e->p[2] - at[2]};
		if (e->alive && e->present && e->appear >= 1 && !e->entering && dot(d, d) < 3 * 3) stagger(e, 2.0f, at);
	}
}

void game_update(float dt, float rdt, const float feet[3], float eye, const float look[3]) {
	if (taken == 0) emit(SND_SHATTER, prize), emit(SND_CRUSH, prize);
	if (taken >= 0) taken += rdt;
	else if (ending >= 0) { // in real time, however slowly the world is going
		int before = word_at(ending), now = word_at(ending += rdt);
		if (now && now != before) emit(now == 1 ? SND_SUPER : SND_HOT, prize);
	}
	bool standing = false, was_hit = hit;
	nav_toward(feet);
	for (int i = 0; i < nspawn; i++) standing |= enemy[i].alive && enemy[i].present;
	if (turn_now + 1 < turns && mode != FOES_OFF && !standing) bring_next_turn(); // only once the last lot are all down
	else if (again && !quiet && !finale && !standing && nspawn && mode != FOES_OFF && !hit) { // endless: from the top
		for (int i = 0; i < nspawn; i++) spawn_enemy(i), enemy[i].present = false;
		turn_now = -1;
		bring_next_turn();
	}
	if (!gated || turn_now > 0 || mode == FOES_OFF) {
		door = fminf(1, door + dt);
		world_set_doors(door > 0.3f);
	}
	for (int i = 0; i < nspawn; i++) {
		Enemy *e = &enemy[i];
		if (!e->alive || !e->present) continue;
		e->appear = fminf(1, e->appear + rdt); // the glass wipe runs in real time, as in the game
		float was = e->yaw;
		float pace = CHEAT(SLOWFOES) ? 0.5f : CHEAT(FASTFOES) ? 1.5f : 1;
		if (!hit && !headshot && !quiet) { think(e, i, dt * pace, feet, eye, look); turn(e, was, dt * pace); } // the hacker just sits
	}
	if (MOD(ONEBULL) && is_gun(me.held) && me.ammo > 1) me.ammo = 1;
	ride_time += dt;
	if ((run_over(feet) || train_hits(feet, RADIUS) || on_the_track(feet)) && !immortal && !CHEAT(GOD)) hit = true;
	for (int i = 0; i < nspawn; i++) {
		Enemy *e = &enemy[i];
		float along[3] = {e->p[0], e->p[1], e->p[2] - 1}; // they are thrown the way it is going
		if (e->alive && e->present && train_hits(e->p, 0.1f)) shatter(e, (float[3]){0, 0, 8}, along);
	}
	if (finale && !hit && mode != FOES_OFF) finale_update(dt > 0 ? dt : 0, feet);
	update_items(dt, feet);
	swap_wait -= dt;
	for (int i = 0; i < MAX_FLASHES; i++) flash[i].life -= dt;
	me.flash = fmaxf(0, me.flash - dt / FLASH_TIME);

	for (int i = 0; i < MAX_BULLETS; i++) {
		Bullet *b = &bullet[i];
		if (!b->live) {
			if (b->fade > 0) b->fade -= dt;
			continue;
		}
		float speed = sqrtf(dot(b->v, b->v)), travel = speed * dt;
		float d[3] = {b->v[0] / speed, b->v[1] / speed, b->v[2] / speed};
		float reach = world_ray(b->p, d, travel, 0);
		while (reach < travel && smash_glass(b->p)) reach = world_ray(b->p, d, travel, 0);
		bool wall = reach < travel;
		float until = reach / speed;
		Item *block = item_in_way(b, dt, &until);
		if (block) reach = until * speed, wall = false;
		if (!b->mine && !b->heard) { // one going past your ear
			float head[3] = {feet[0] - b->p[0], feet[1] + eye - b->p[1], feet[2] - b->p[2]};
			if (dot(head, head) < 1.5f * 1.5f) { b->heard = true; emit(SND_WHIZ, b->p); }
		}
		int steps = (int)(reach / 0.1f) + 1;
		float stop[3]; // where it struck, if it did
		for (int k = 0; k < 3; k++) stop[k] = b->p[k] + d[k] * reach;
		for (int s = 0; s <= steps && b->live; s++) {
			float p[3];
			for (int k = 0; k < 3; k++) p[k] = b->p[k] + d[k] * reach * s / steps;
			if (meet_bullet(b, p, dt)) {
				b->live = false;
				memcpy(stop, p, 12);
				break;
			}
			if (b->mine) {
				for (int j = 0; j < nspawn; j++) {
					Enemy *e = &enemy[j];
					if (e->alive && e->present && p[1] > e->p[1] && p[1] < e->p[1] + 1.9f && hypotf(p[0] - e->p[0], p[2] - e->p[2]) < 0.35f) {
						shatter(e, b->v, p);
						b->live = false;
						memcpy(stop, p, 12);
						break;
					}
				}
			} else if (!hit && p[1] > feet[1] + 0.3f && p[1] < feet[1] + eye + 0.15f && hypotf(p[0] - feet[0], p[2] - feet[2]) < 0.25f) {
				if (!immortal && !CHEAT(GOD)) hit = true;
				b->live = false;
				memcpy(stop, p, 12);
			}
			if (!b->mine && b->live) // a stray one breaks whoever else is in the way
				for (int j = 0; j < nspawn; j++) {
					Enemy *e = &enemy[j];
					if (j != b->by && e->alive && e->present && e->appear >= 1 && !e->entering && p[1] > e->p[1] && p[1] < e->p[1] + 1.9f && hypotf(p[0] - e->p[0], p[2] - e->p[2]) < 0.35f) {
						shatter(e, b->v, p);
						b->live = false;
						memcpy(stop, p, 12);
						break;
					}
				}
		}
		if (block && b->live) { shot_apart(block); b->live = false; }
		for (int k = 0; k < 3; k++) b->p[k] += b->v[k] * dt;
		b->life -= dt;
		if (wall && b->live) {
			float end[3] = {b->from[0], b->from[1], b->from[2]};
			for (int k = 0; k < 3; k++) end[k] = b->p[k] - b->v[k] * dt + d[k] * reach;
			emit(SND_WALL, end);
		}
		if (wall || !b->live || b->life <= 0) { // stopped: leave the trail ending where it stopped
			if (wall || !b->live) memcpy(b->p, stop, 12);
			b->live = false;
			b->fade = TRAIL_FADE;
		}
	}

	for (int n = 0; n < MAX_BURSTS; n++)
		if (bursts[n].life > 0) {
			Burst *b = &bursts[n];
			for (int k = 0; k < CLINKS; k++)
				if (b->clink[k] > b->t && b->clink[k] <= b->t + dt) emit(SND_PIECE, b->land[k]);
			b->life -= dt; b->t += dt;
		}
	if (immortal) hit = false;
	if (hit && !was_hit) emit(SND_HIT, feet);
}

// ---------------- geometry for bullets, guns and shards ----------------
const float LIGHT[3] = {0.303f, 0.808f, -0.505f};

// dark red glass: bright where the surface turns away from you, and glinting where it catches the light
// (source/crystal.v.pica does the same sum for the enemies still in one piece)
void crystal(const float n[3], const float view[3], uint8_t rgb[3]) {
	static const float deep[3] = {0.37f, 0, 0.09f}, base[3] = {0.80f, 0.02f, 0.02f}, rim[3] = {1, 0.27f, 0.16f}, glint[3] = {1, 0.75f, 0.47f};
	float nl = dot(n, LIGHT), nv = dot(n, view);
	float g = fmaxf(0, 2 * nv * nl - dot(view, LIGHT)); // the light mirrored in the surface
	g *= g; g *= g; g *= g;
	float lit = 0.5f + 0.5f * nl, face = fminf(fabsf(nv), 1), edge = (1 - face) * (1 - face);
	for (int i = 0; i < 3; i++) {
		float c = (deep[i] + lit * (base[i] - deep[i])) * (0.7f + 0.3f * (1 - face));
		c += edge * (rim[i] - c) + g * glint[i];
		rgb[i] = fminf(c, 1) * 255;
	}
}

// right and up for a flight direction
static void basis(const float *f, float *r, float *u) {
	float flat = hypotf(f[0], f[2]);
	r[0] = flat > 1e-4f ? f[2] / flat : 1; r[1] = 0; r[2] = flat > 1e-4f ? -f[0] / flat : 0;
	cross(u, f, r);
}

// a three-sided tube behind the bullet, as the game's TrailBuilder makes it
static Vtx *trail(Vtx *v, const float *head, const float *f, const float *r, const float *u,
                  float length, float radius, uint8_t head_alpha, uint8_t tail_alpha) {
	static const float ring[3][2] = {{0, 1}, {0.866f, -0.5f}, {-0.866f, -0.5f}};
	for (int s = 0; s < 3; s++) {
		Vtx q[4];
		for (int k = 0; k < 4; k++) {
			const float *o = ring[(s + (k & 1)) % 3];
			float back = k & 2 ? length : 0;
			q[k] = (Vtx){head[0] - f[0] * back + (r[0] * o[0] + u[0] * o[1]) * radius,
			             head[1] - f[1] * back + (r[1] * o[0] + u[1] * o[1]) * radius,
			             head[2] - f[2] * back + (r[2] * o[0] + u[2] * o[1]) * radius,
			             255, 0, 0, k & 2 ? tail_alpha : head_alpha};
		}
		*v++ = q[0]; *v++ = q[1]; *v++ = q[2];
		*v++ = q[2]; *v++ = q[1]; *v++ = q[3];
	}
	return v;
}

static float trail_length(const Bullet *b, float speed, float seconds) {
	float d[3] = {b->p[0] - b->from[0], b->p[1] - b->from[1], b->p[2] - b->from[2]};
	return fminf(sqrtf(dot(d, d)), speed * seconds);
}

int game_vertices(Vtx *out, const float cam[3], int *clear) {
	Vtx *v = out;
	for (int i = 0; i < MAX_CHIPS; i++) {
		const Chip *c = &chip[i];
		if (c->life <= 0) continue;
		float r = 0.05f * fminf(1, c->life * 2), a = c->life * 9 + i;
		for (int k = 0; k < 3; k++) {
			float t = a + k * 2.094f;
			*v++ = (Vtx){c->p[0] + cosf(t) * r, c->p[1] + sinf(t) * r, c->p[2] + sinf(t * 1.7f) * r, 20, 20, 24, 255};
		}
	}
	for (int i = 0; i < MAX_BULLETS; i++) {
		Bullet *b = &bullet[i];
		if (!b->live) continue;
		float speed = sqrtf(dot(b->v, b->v)), f[3] = {b->v[0] / speed, b->v[1] / speed, b->v[2] / speed}, r[3], u[3];
		basis(f, r, u);
		for (uint32_t n = 0; n < M->bullet_nv; n++) {
			const Vtx *m = &M->bullet[n];
			*v++ = (Vtx){b->p[0] + r[0] * m->x + u[0] * m->y + f[0] * m->z, b->p[1] + r[1] * m->x + u[1] * m->y + f[1] * m->z,
			             b->p[2] + r[2] * m->x + u[2] * m->y + f[2] * m->z, m->r, m->g, m->b, 255};
		}
	}
	v = prize_vertices(v);
	Vtx *solid_end = v;
	for (int i = 0; i < MAX_BULLETS; i++) {
		Bullet *b = &bullet[i];
		float k = b->live ? 1 : b->fade / TRAIL_FADE;
		if (k <= 0) continue;
		float speed = sqrtf(dot(b->v, b->v)), f[3] = {b->v[0] / speed, b->v[1] / speed, b->v[2] / speed}, r[3], u[3];
		basis(f, r, u);
		v = trail(v, b->p, f, r, u, trail_length(b, speed, 0.15f), 0.009f, 255 * k, 0); // core, thinning to nothing
		v = trail(v, b->p, f, r, u, trail_length(b, speed, 0.2f), 0.02f, 110 * k, 0);  // soft sleeve
	}
	*clear = v - solid_end;
	return v - out;
}

int glow_vertices(Vtx *out, const float cam[3], const float (*light)[3], int n) {
	static const float ring[11][2] = {{1, 0}, {.809f, .588f}, {.309f, .951f}, {-.309f, .951f}, {-.809f, .588f}, {-1, 0},
	                                  {-.809f, -.588f}, {-.309f, -.951f}, {.309f, -.951f}, {.809f, -.588f}, {1, 0}};
	Vtx *v = out;
	for (int i = 0; i < n; i++) {
		float to[3], right[3], up[3];
		sub(to, cam, light[i]);
		float len = sqrtf(dot(to, to)), flat = hypotf(to[0], to[2]);
		if (len < 0.6f) continue;
		for (int k = 0; k < 3; k++) to[k] /= len;
		right[0] = flat > 1e-4f ? to[2] / (flat / len) : 1; right[1] = 0; right[2] = flat > 1e-4f ? -to[0] / (flat / len) : 0;
		cross(up, to, right);
		// a little toward the viewer, so the glowing box does not slice through its own light
#define AT(r, a, alpha) (Vtx){light[i][0] + to[0] * 0.3f + (right[0] * ring[a][0] + up[0] * ring[a][1]) * (r), \
		light[i][1] + to[1] * 0.3f + (right[1] * ring[a][0] + up[1] * ring[a][1]) * (r), \
		light[i][2] + to[2] * 0.3f + (right[2] * ring[a][0] + up[2] * ring[a][1]) * (r), 255, 255, 255, alpha}
		for (int a = 0; a < 10; a++) {
			*v++ = AT(0, 0, 230); *v++ = AT(0.17f, a, 160); *v++ = AT(0.17f, a + 1, 160);
			*v++ = AT(0.17f, a, 160); *v++ = AT(0.5f, a, 0); *v++ = AT(0.17f, a + 1, 160);
			*v++ = AT(0.17f, a + 1, 160); *v++ = AT(0.5f, a, 0); *v++ = AT(0.5f, a + 1, 0);
		}
#undef AT
	}
	return v - out;
}

// how far a staggered enemy is leaning back, radians

// a soft round patch of dark on the floor under a point
static Vtx *blot(Vtx *v, float x, float y, float z, float r, uint8_t dark) {
	for (int a = 0; a < 10; a++) {
		float t0 = a * 0.62832f, t1 = (a + 1) * 0.62832f;
		*v++ = (Vtx){x, y, z, 0, 0, 0, dark};
		*v++ = (Vtx){x + cosf(t0) * r, y, z + sinf(t0) * r, 0, 0, 0, 0};
		*v++ = (Vtx){x + cosf(t1) * r, y, z + sinf(t1) * r, 0, 0, 0, 0};
	}
	return v;
}

// under the enemies and the things lying about; see-through, 30 vertices each
int game_shadows(Vtx *out) {
	Vtx *v = out;
	for (int i = 0; i < nspawn; i++)
		if (enemy[i].alive && enemy[i].present) v = blot(v, enemy[i].p[0], enemy[i].p[1] + 0.012f, enemy[i].p[2], 0.55f, 150 * enemy[i].appear);
	for (int i = 0; i < MAX_ITEMS; i++) {
		float g;
		if (item[i].live && world_ground(item[i].p, &g)) v = blot(v, item[i].p[0], g + 0.012f, item[i].p[2], 0.3f, 90);
	}
	return v - out;
}

// a star of light at an enemy's gun
static float noise(unsigned n) {
	n = (n << 13) ^ n;
	return ((n * (n * n * 15731u + 789221u) + 1376312589u) & 0xffffff) / 16777216.0f;
}
// The muzzle flash: a patch of small glowing triangles, like the original's, thinning out as it ages.
int flash_burst(Vtx *out, const float c[3], const float right[3], const float up[3], float radius, float age, unsigned seed) {
	Vtx *v = out;
	float side = radius * 0.42f, high = side * 0.866f, w = 0.13f;
	int a = (int)(250 * (1 - age * age));
#define AT(x, y, R, G, B, A) (*v++ = (Vtx){c[0] + right[0] * (x) + up[0] * (y), c[1] + right[1] * (x) + up[1] * (y), \
                                           c[2] + right[2] * (x) + up[2] * (y), R, G, B, A})
	for (int row = -3; row < 3; row++)
		for (int col = -6; col < 6; col++) {
			if (v - out > FLASH_VERTS - 21) return v - out;
			bool flip = (row + col) & 1;
			float x = col * side * 0.5f, y = row * high, p[3][2] = {
				{x - side * 0.5f, y + (flip ? high : 0)}, {x + side * 0.5f, y + (flip ? high : 0)}, {x, y + (flip ? 0 : high)}};
			float mx = (p[0][0] + p[1][0] + p[2][0]) / 3, my = (p[0][1] + p[1][1] + p[2][1]) / 3;
			float d = hypotf(mx, my) / radius, n = noise(seed * 131 + (row + 4) * 16 + col + 7);
			if (d > 0.85f + 0.3f * n || n < age * 0.85f) continue;
			for (int k = 0; k < 3; k++) AT(p[k][0], p[k][1], 165, 220, 250, a / 6);
			for (int k = 0; k < 3; k++) { // its edges, as thin strips
				float *s = p[k], *e = p[(k + 1) % 3];
				float sx = s[0] + (mx - s[0]) * w, sy = s[1] + (my - s[1]) * w, ex = e[0] + (mx - e[0]) * w, ey = e[1] + (my - e[1]) * w;
				AT(s[0], s[1], 255, 255, 255, a); AT(e[0], e[1], 255, 255, 255, a); AT(ex, ey, 190, 232, 255, a);
				AT(s[0], s[1], 255, 255, 255, a); AT(ex, ey, 190, 232, 255, a); AT(sx, sy, 190, 232, 255, a);
			}
		}
#undef AT
	return v - out;
}
int game_flashes(Vtx *out, const float right[3], const float up[3]) {
	Vtx *v = out;
	for (int i = 0; i < MAX_FLASHES; i++) {
		const Flash *f = &flash[i];
		if (f->life > 0) v += flash_burst(v, f->p, right, up, 0.27f, 1 - f->life / FLASH_TIME, i * 7 + 3);
	}
	return v - out;
}

bool game_enemy(int i, Pose *pose, float pos[3], float *yaw, float *appear) {
	if (i >= nspawn || !enemy[i].alive || !enemy[i].present) return false;
	*pose = pose_of(&enemy[i]);
	memcpy(pos, enemy[i].p, 12);
	*yaw = enemy[i].yaw;
	*appear = enemy[i].appear;
	return true;
}
// where to draw the moving part that runs by itself (-1: none): an offset from where it was built, and a turn
int game_ride(float off[3]) {
	off[0] = off[1] = off[2] = 0;
	if (drive_span > 0) { // DRIVES in tools/level.py: the truck and the car
		float at = fminf(1, ride_time / drive_span) * (DRIVE_KEYS - 1);
		int i = at >= DRIVE_KEYS - 1 ? DRIVE_KEYS - 2 : (int)at;
		for (int k = 0; k < 3; k++) off[k] = drive_key[i][k] + (drive_key[i + 1][k] - drive_key[i][k]) * (at - i);
		return ride;
	}
	// TrainRideIn.anim: where the train is along its track, less where the level was built with it
	const float t0 = 35.263573f, t1 = -39.65507f, t2 = -52.649933f, slope = -14.677936f;
	float t = ride_time, z;
	if (t < 5) { float u = t / 5; z = t0 + (t1 - t0) * u * u * (3 - 2 * u) + slope * 5 * u * u * (u - 1); }
	else { float u = fminf(1, (t - 5) / 1.6f); z = t1 + (t2 - t1) * u * u * (3 - 2 * u) + slope * 1.6f * u * (u - 1) * (u - 1); }
	off[1] = 36.8f - z; // the port mirrors z
	return ride;
}

float game_doors(void) { return door; }
float game_time(void) { return ride_time; }
int game_enemies_left(void) {
	int n = 0;
	for (int i = 0; i < nspawn; i++) n += enemy[i].alive;
	return n;
}
void game_time_shift(float seconds, float speed) { time_shift(seconds, speed); }
int game_standing(void) {
	int n = 0;
	for (int i = 0; i < nspawn; i++) n += enemy[i].alive && enemy[i].present;
	return n;
}
bool game_player_hit(void) { return hit; }

// ---------------- replay ----------------
// Your run is kept as pictures of the moving things, taken every so much GAME time, and shown again at a
// steady rate: however long you stood thinking, it plays back at full speed.
#define REPLAY_BYTES (4u << 20)
#define KEPT_BURSTS 24
static uint8_t *tape;
static size_t tape_used, play_at;
static int frames, shown;
static float every = 1.0f / 30, waited, after, play_wait;
static Burst *kept;
static int serial;
static SoundEvent heard[MAX_SOUNDS];
static int nheard;

static void recording_reset(void) {
	if (!tape) tape = malloc(REPLAY_BYTES), kept = malloc(KEPT_BURSTS * sizeof *kept);
	tape_used = 0; frames = 0; every = 1.0f / 30; waited = 1; after = 0; serial = 0; nheard = 0;
}
static void keep_burst(Burst *b) {
	b->serial = ++serial;
	if (kept) kept[b->serial % KEPT_BURSTS] = *b;
}
static void keep_sounds(const SoundEvent *s, int n) {
	for (int i = 0; i < n && nheard < MAX_SOUNDS; i++) heard[nheard++] = s[i];
}

// a picture: its size, then only what is there
static uint8_t *put(uint8_t *p, const void *v, size_t n) { memcpy(p, v, n); return p + n; }
static const uint8_t *get(const uint8_t *p, void *v, size_t n) { memcpy(v, p, n); return p + n; }
#define LIVE(arr, n, test) do { uint16_t count = 0; uint8_t *head = p; p += 2; \
	for (int i = 0; i < (n); i++) if (test) { *p++ = i; p = put(p, &(arr)[i], sizeof (arr)[0]); count++; } memcpy(head, &count, 2); } while (0)
#define BACK(arr, n) do { memset(arr, 0, sizeof arr); uint16_t count; p = get(p, &count, 2); \
	while (count--) { int i = *p++; p = get(p, &(arr)[i], sizeof (arr)[0]); } } while (0)

// when the tape is full, every other picture goes and they are taken half as often: a run is never cut short
static void thin(void) {
	size_t from = 0, to = 0;
	int n = 0;
	while (from < tape_used) {
		uint32_t size;
		memcpy(&size, tape + from, 4);
		if (n++ & 1) { memmove(tape + to, tape + from, size); to += size; }
		from += size;
	}
	// (the sounds of the dropped pictures go with them)
	tape_used = to; frames /= 2; every *= 2;
}

void game_record(float gdt, float rdt, const float feet[3], float eye, float yaw, float pitch) {
	if (!tape || !kept || hit) return;
	if (ending >= 0 && (after += rdt) > 1) return; // a moment after the last one breaks
	waited += ending >= 0 ? rdt : gdt;
	if (waited < every) return;
	waited = fmodf(waited, every);
	size_t most = 64 + 5 * sizeof(float) * 4 + sizeof enemy + sizeof bullet + sizeof item + sizeof chip + sizeof flash +
	              sizeof me + sizeof pane_gone + sizeof heard + sizeof prize + 1024;
	if (tape_used + most > REPLAY_BYTES) thin();
	uint8_t *base = tape + tape_used, *p = base + 4;
	float look[6] = {feet[0], feet[1], feet[2], eye, yaw, pitch};
	p = put(p, look, sizeof look);
	p = put(p, &door, 4); p = put(p, &ending, 4); p = put(p, prize, sizeof prize); p = put(p, &turn_now, sizeof turn_now); p = put(p, &ride_time, 4);
	p = put(p, &me, sizeof me); p = put(p, pane_gone, sizeof pane_gone); p = put(p, flash, sizeof flash);
	LIVE(enemy, MAX_SPAWNS, enemy[i].alive && enemy[i].present);
	LIVE(bullet, MAX_BULLETS, bullet[i].live || bullet[i].fade > 0);
	LIVE(item, MAX_ITEMS, item[i].live);
	LIVE(chip, MAX_CHIPS, chip[i].life > 0);
	for (int i = 0; i < MAX_BURSTS; i++) {
		p = put(p, &bursts[i].serial, sizeof serial); p = put(p, &bursts[i].life, 4); p = put(p, &bursts[i].t, 4);
	}
	*p++ = nheard;
	p = put(p, heard, nheard * sizeof *heard);
	nheard = 0;
	uint32_t size = p - base;
	memcpy(base, &size, 4);
	tape_used += size;
	frames++;
}

static void show(const uint8_t *p, float feet[3], float *eye, float *yaw, float *pitch) {
	float look[6];
	p += 4;
	p = get(p, look, sizeof look);
	memcpy(feet, look, 12); *eye = look[3]; *yaw = look[4]; *pitch = look[5];
	p = get(p, &door, 4); p = get(p, &ending, 4); p = get(p, prize, sizeof prize); p = get(p, &turn_now, sizeof turn_now); p = get(p, &ride_time, 4);
	p = get(p, &me, sizeof me); p = get(p, pane_gone, sizeof pane_gone); p = get(p, flash, sizeof flash);
	world_set_doors(door > 0.3f);
	BACK(enemy, MAX_SPAWNS);
	BACK(bullet, MAX_BULLETS);
	BACK(item, MAX_ITEMS);
	BACK(chip, MAX_CHIPS);
	for (int i = 0; i < MAX_BURSTS; i++) {
		int id; float life, t;
		p = get(p, &id, sizeof id); p = get(p, &life, 4); p = get(p, &t, 4);
		if (id && kept[id % KEPT_BURSTS].serial == id) {
			if (bursts[i].serial != id) bursts[i] = kept[id % KEPT_BURSTS];
			bursts[i].life = life; bursts[i].t = t;
		} else bursts[i].life = 0;
	}
	int n = *p++;
	for (int i = 0; i < n && nsounds < MAX_SOUNDS; i++) { p = get(p, &sounds[nsounds], sizeof *sounds); nsounds++; }
}

bool game_replay_start(void) {
	if (frames < 15) return false;
	play_at = 0; shown = 0; play_wait = 1;
	taken = -1;
	return true;
}

// false once it has all been shown
bool game_replay_step(float rdt, float feet[3], float *eye, float *yaw, float *pitch) {
	play_wait += rdt;
	while (play_wait >= 1.0f / 30) {
		if (play_at >= tape_used) return false;
		uint32_t size;
		memcpy(&size, tape + play_at, 4);
		show(tape + play_at, feet, eye, yaw, pitch);
		play_at += size; shown++;
		play_wait = play_wait >= 1 ? 0 : play_wait - 1.0f / 30;
	}
	return true;
}
