// gcc -O2 -Wall -Isource tests/test_world.c source/world.c source/sound.c -lm -o /tmp/test_world && /tmp/test_world romfs
#include "world.h"
#include "sound.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int fails;
#define CHECK(ok, ...) do { printf("%s ", (ok) ? "pass" : "FAIL"); printf(__VA_ARGS__); printf("\n"); if (!(ok)) fails++; } while (0)

static FILE *openf(const char *dir, const char *name) {
	char path[512];
	snprintf(path, sizeof path, "%s/%s", dir, name);
	FILE *f = fopen(path, "rb");
	if (!f) { printf("missing %s\n", path); exit(1); }
	return f;
}
static void *block(FILE *f, size_t n) {
	void *p = malloc(n);
	if (!p || fread(p, 1, n, f) != n) exit(1);
	return p;
}

static SoundEvent said[MAX_SOUNDS];
static int nsaid;
// which sounds have been asked for, one bit each
static unsigned heard(void) {
	unsigned bits = 0;
	nsaid = game_sounds(said);
	for (int i = 0; i < nsaid; i++) bits |= 1u << said[i].kind;
	return bits;
}

int main(int argc, char **argv) {
	char path[512];
	snprintf(path, sizeof path, "%s/coll.bin", argv[1]);
	FILE *f = fopen(path, "rb");
	uint32_t n, door_first;
	if (!f || fread(&n, 4, 1, f) != 1 || fread(&door_first, 4, 1, f) != 1) return 1;
	float *t = malloc(n * 36), spawn[4];
	if (fread(t, 36, n, f) != n || !world_init(t, n, door_first)) return 1;
	fclose(f);
	snprintf(path, sizeof path, "%s/level_full.bin", argv[1]);
	f = fopen(path, "rb");
	fseek(f, 8, SEEK_SET);
	if (fread(spawn, 4, 4, f) != 4) return 1;
	fclose(f);

	float feet[3] = {spawn[0], spawn[1] - 1.6f, spawn[2]}, g = 0;
	bool floor = world_ground(feet, &g);
	CHECK(floor, "floor under spawn: camera %.2f, floor %.2f", spawn[1], g);
	if (floor) feet[1] = g;
	float eye = spawn[1] - g > 1.4f && spawn[1] - g < 1.8f ? spawn[1] - g : 1.6f;

	// walk in 16 directions for 10 s each: must never leave the floor or end inside a wall
	int lost = 0, through = 0;
	float farthest = 0;
	for (int d = 0; d < 16; d++) {
		float p[3] = {feet[0], feet[1], feet[2]}, vy = 0, a = d * 6.2832f / 16;
		for (int i = 0; i < 600; i++) {
			float old[3] = {p[0], p[1] + 1.1f, p[2]};
			world_move(p, cosf(a) * 4 / 60, sinf(a) * 4 / 60);
			world_fall(p, &vy, 1.0f / 60);
			if (!world_ground(p, &g)) lost++;
			float v[3] = {p[0] - old[0], p[1] + 1.1f - old[1], p[2] - old[2]}, len = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
			if (len > 1e-3f) { for (int k = 0; k < 3; k++) v[k] /= len; if (world_ray(old, v, len, 0) < len) through++; }
		}
		float dist = hypotf(p[0] - feet[0], p[2] - feet[2]);
		if (dist > farthest) farthest = dist;
	}
	CHECK(!lost, "never off the floor (%d bad steps)", lost);
	CHECK(!through, "never passed through a surface (%d crossings)", through);
	CHECK(farthest > 2, "can actually walk: farthest %.1f m", farthest);

	CHECK(time_scale_target(0, 0) < 0.05f, "still: time %.0f%%", time_scale_target(0, 0) * 100);
	CHECK(time_scale_target(2, 0) == 0.5f, "half walking speed: time %.0f%%", time_scale_target(2, 0) * 100);
	CHECK(time_scale_target(4, 0) == 1, "full walk: time 100%%");
	CHECK(time_scale_target(0, 95) == 1, "quick turn: time 100%%");

	static Model m;
	static Spawn sp[MAX_ENEMIES];
	static Gate gate;
	uint32_t h[4], ns;
	f = openf(argv[1], "enemy.bin");
	fseek(f, 4, SEEK_SET);
	if (fread(h, 4, 4, f) != 4) return 1;
	m.nv = h[0]; m.nshards = h[1]; m.nframes = h[3];
	m.shard = block(f, h[1] * sizeof(Range));
	m.clip = block(f, h[2] * sizeof(Clip));
	m.hand = block(f, h[3] * 48);
	m.pose = block(f, (size_t)h[3] * h[0] * sizeof(PoseVtx));
	fclose(f);
	f = openf(argv[1], "gun.bin");
	if (fread(&m.gun_nv, 4, 1, f) != 1) return 1;
	m.gun = block(f, m.gun_nv * sizeof(Vtx));
	fclose(f);
	f = openf(argv[1], "bullet.bin");
	if (fread(&m.bullet_nv, 4, 1, f) != 1) return 1;
	m.bullet = block(f, m.bullet_nv * sizeof(Vtx));
	fclose(f);
	f = openf(argv[1], "doors.bin");
	float hx[2][2];
	for (int k = 0; k < 2; k++) {
		float hinge[4], c[4];
		uint32_t cnt[2];
		if (fread(hinge, 4, 4, f) != 4 || fread(c, 4, 4, f) != 4 || fread(cnt, 4, 2, f) != 2) return 1;
		fseek(f, cnt[0] * 16 + ((cnt[1] * 2 + 3) & ~3u), SEEK_CUR);
		hx[k][0] = hinge[0]; hx[k][1] = hinge[2];
	}
	gate = (Gate){hx[0][0], hx[0][1], hx[1][0], hx[1][1]};
	fclose(f);
	f = openf(argv[1], "spawns.bin");
	if (fread(&ns, 4, 1, f) != 1 || ns > MAX_ENEMIES || fread(sp, sizeof(Spawn), ns, f) != ns) return 1;
	fclose(f);
	game_init(&m, sp, ns, &gate);
	CHECK(ns == 8, "%u spawn points, %u shards per enemy", ns, m.nshards);

	static Vtx v[MAX_DYN_VERTS];
	float head[3] = {feet[0], feet[1] + eye, feet[2]}, e[3], eyaw, ap;
	float ahead[3] = {0, 0, 1}, away[3] = {feet[0], feet[1] - 50, feet[2]}; // nothing reaches down there
	Pose fr;

	game_reset(FOES_PISTOLS);
	game_stress();
	for (int i = 0; i < 8; i++) {
		game_enemy(i, &fr, e, &eyaw, &ap);
		float gy;
		CHECK(world_ground(e, &gy) && fabsf(gy - e[1]) < 0.3f, "enemy %d (wave %u) stands on floor at %.1f %.1f", i, sp[i].wave + 1, e[0], e[2]);
	}

	{ // the second wave only comes once the first is gone, and flies together over a second of real time
		game_reset(FOES_PISTOLS);
		int there = 0;
		for (int i = 0; i < 8; i++) there += game_enemy(i, &fr, e, &eyaw, &ap);
		CHECK(there == 4, "%d enemies at the start", there);
		for (int i = 0; i < 3; i++) game_break(i, head);
		for (int s = 0; s < 60; s++) game_update(1.0f / 60, 1.0f / 60, away, eye, ahead);
		CHECK(!game_enemy(4, &fr, e, &eyaw, &ap) && game_doors() == 0, "one of the first left: nobody else yet, gates shut");
		heard();
		game_break(3, head);
		game_update(0, 0, away, eye, ahead);
		unsigned ev = heard();
		CHECK((ev >> SND_SHATTER & 1) && (ev >> SND_CRUSH & 1) && (ev >> SND_SPAWN & 1), "shatter and arrival sounds asked for");
		for (int s = 0; s < 30; s++) game_update(0, 1.0f / 60, away, eye, ahead);
		bool on = game_enemy(4, &fr, e, &eyaw, &ap);
		CHECK(on && ap > 0.4f && ap < 0.6f, "half way in after half a second with time stopped (%.2f)", ap);
		float r[12], white;
		int flying = 0;
		for (uint32_t i = 0; i < m.nshards; i++) flying += game_assemble(4, i, &white, r) && fabsf(r[7]) > 0.02f;
		CHECK(flying > 10, "%d of %u pieces still on their way at half time", flying, m.nshards);
		game_update(0, 0.4f, away, eye, ahead); // to 0.9
		int home = 0;
		for (uint32_t i = 0; i < m.nshards; i++)
			home += game_assemble(4, i, &white, r) && white == 0 && fabsf(r[0] - 1) < 0.01f && fabsf(r[3]) < 0.01f && fabsf(r[7]) < 0.01f && fabsf(r[11]) < 0.01f;
		CHECK(home > (int)m.nshards / 2, "%d pieces settled and red near the end", home);
		for (int s = 0; s < 40; s++) game_update(0, 1.0f / 60, away, eye, ahead);
		for (int s = 0; s < 40; s++) game_update(0, 1.0f / 60, away, eye, ahead);
		game_enemy(4, &fr, e, &eyaw, &ap);
		CHECK(ap == 1, "fully there after a second");
		int pieces = 0;
		BurstInfo info;
		float fall[4], rows[12];
		for (int b = 0; b < MAX_BURSTS; b++)
			if (game_burst(b, &info))
				for (uint32_t i = 0; i < m.nshards; i++) pieces += game_shard(b, i, fall, rows);
		CHECK(pieces > 0, "%d pieces to draw", pieces);
	}

	{ // where sounds come from
		game_reset(FOES_PISTOLS);
		heard();
		game_break(0, head);
		heard();
		float at[3] = {said[0].pos[0], said[0].pos[1], said[0].pos[2]};
		game_enemy(1, &fr, e, &eyaw, &ap);
		CHECK(nsaid == 2 && fabsf(at[1] - 1.25f - feet[1]) < 0.8f, "breaking is heard where the enemy stood");
		int clinks = 0;
		for (int s = 0; s < 60 * 4; s++) { game_update(1.0f / 60, 1.0f / 60, away, eye, ahead); heard(); for (int i = 0; i < nsaid; i++) clinks += said[i].kind == SND_PIECE; }
		CHECK(clinks == 3, "%d pieces heard landing", clinks);
		float ear[3] = {0, 0, 0}, right[3] = {1, 0, 0}, near[3] = {2, 0, 0}, far[3] = {12, 0, 0}, left[3] = {-2, 0, 0}, l, r, l2, r2;
		sound_mix(SND_FOE_SHOT, near, ear, right, &l, &r);
		CHECK(r > l * 3, "a shot on your right: left %.2f, right %.2f", l, r);
		sound_mix(SND_FOE_SHOT, left, ear, right, &l2, &r2);
		CHECK(fabsf(l2 - r) < 1e-4f && fabsf(r2 - l) < 1e-4f, "and mirrored on your left");
		sound_mix(SND_FOE_SHOT, far, ear, right, &l2, &r2);
		CHECK(r2 < r * 0.8f, "quieter at 12 m than at 2 m: %.2f, %.2f", r2, r);
		sound_mix(SND_HIT, far, ear, right, &l, &r);
		CHECK(l == 1 && r == 1, "your own death is not placed in the room");
		for (int k = 0; k < SND_COUNT; k++)
			for (int n = 0; n < 50; n++) {
				int c = sound_clip(k);
				float p = sound_pitch(k);
				if (c < 0 || c >= CLIPS || p < 0.59f || p > 1.41f) { CHECK(0, "sound %d: clip %d pitch %f", k, c, p); n = 50; }
			}
		float scale = 0, slow = 0, fast = 0;
		for (int s = 0; s < 120; s++) slow = sound_time(&scale, 0.03f, 1.0f / 60);
		for (int s = 0; s < 120; s++) fast = sound_time(&scale, 1, 1.0f / 60);
		CHECK(slow < 0.36f && fast > 0.99f, "sounds drag to %.2f speed when time crawls, %.2f at full", slow, fast);
		static Vtx glow[2 * GLOW_VERTS];
		float lamps[2][3] = {{0, 3, 0}, {4, 3, 0}}, cam[3] = {2, 1.6f, 5};
		CHECK(glow_vertices(glow, cam, (const float(*)[3])lamps, 2) == 2 * GLOW_VERTS, "soft light made for each lamp");
	}

	{ // body swap: you trade places, he is left without his gun, and it has to recharge
		game_swap_rule(1);
		game_reset(FOES_PISTOLS);
		game_stress(); // nobody can shoot you while they arrive
		for (int k = 0; k < 120; k++) game_update(1.0f / 60, 1.0f / 60, feet, eye, (float[3]){0, 0, -1});
		game_enemy(0, &fr, e, &eyaw, &ap);
		float me[3] = {feet[0], feet[1], feet[2]}, from[3] = {me[0], me[1] + eye, me[2]}, yw = 0;
		float fw[3] = {e[0] - from[0], e[1] + 1.2f - from[1], e[2] - from[2]}, len = hypotf(hypotf(fw[0], fw[1]), fw[2]);
		for (int k = 0; k < 3; k++) fw[k] /= len;
		float was[3] = {e[0], e[1], e[2]}, now[3];
		bool done = game_swap(me, from, fw, &yw);
		game_enemy(0, &fr, now, &eyaw, &ap);
		CHECK(done && hypotf(me[0] - was[0], me[2] - was[2]) < 0.01f && hypotf(now[0] - feet[0], now[2] - feet[2]) < 0.01f,
		      "swap %d: you at %.1f %.1f, he at %.1f %.1f", done, me[0], me[2], now[0], now[2]);
		CHECK(!game_swap_ready(), "swap ready again at once");
		game_swap_rule(2);
	}

	{ // endless: they come back once all are down; challenge rules stop you taking things
		game_rules(true, 1u << MOD_NOPICKUP);
		game_reset(FOES_PISTOLS);
		int all = game_enemies_left();
		game_stress();
		for (int n = 0; n < 60 && game_enemies_left(); n++) for (int i = 0; i < MAX_SPAWNS; i++) game_break(i, head);
		game_update(1.0f / 60, 1.0f / 60, feet, eye, (float[3]){0, 0, -1});
		CHECK(game_enemies_left() == all && !game_ending() && game_kills() >= all, "endless: %d back of %d, %d down", game_enemies_left(), all, game_kills());
		CHECK(game_player()->held == IT_FIST && !game_take(head, (float[3]){0, 0, -1}), "bare hands takes nothing");
		game_rules(false, 0);
	}

	{ // replay: a run is kept and shown again
		game_reset(FOES_PISTOLS);
		float f[3] = {feet[0], feet[1], feet[2]};
		for (int n = 0; n < 120; n++) { f[0] = feet[0] + n * 0.01f; game_update(1.0f / 60, 1.0f / 60, f, eye, (float[3]){0, 0, -1}); game_record(1.0f / 60, 1.0f / 60, f, eye, n * 0.01f, 0); }
		int left = game_enemies_left();
		game_reset(FOES_OFF);
		game_reset(FOES_PISTOLS);
		for (int n = 0; n < 120; n++) { f[0] = feet[0] + n * 0.01f; game_record(1.0f / 60, 1.0f / 60, f, eye, n * 0.01f, 0); }
		CHECK(game_replay_start(), "replay starts");
		float r[3], e, y, pp; int steps = 0;
		while (game_replay_step(1.0f / 60, r, &e, &y, &pp) && steps < 1000) steps++;
		CHECK(steps > 100 && steps < 140 && fabsf(r[0] - f[0]) < 0.05f && fabsf(y - 1.19f) < 0.05f && game_enemies_left() > 0 && left > 0, "replay: %d frames for 120 recorded, ends at %.2f", steps, y);
		for (int k = 0; k < 40000; k++) game_record(1.0f / 30, 1.0f / 30, f, eye, 0, 0);
		CHECK(game_replay_start(), "a very long run is thinned, not lost");
		steps = 0;
		while (game_replay_step(1.0f / 30, r, &e, &y, &pp) && steps < 100000) steps++;
		CHECK(steps > 100 && steps < 40000, "long run shows %d pictures", steps);
		game_reset(FOES_PISTOLS);
	}

	{ // an enemy behind you waits longer than one you can see
		float t[2];
		for (int behind = 0; behind < 2; behind++) {
			game_reset(FOES_PISTOLS);
			for (int i = 1; i < 4; i++) game_break(i, head);
			game_enemy(0, &fr, e, &eyaw, &ap);
			float look[3] = {e[0] - feet[0], 0, e[2] - feet[2]};
			if (behind) look[0] = -look[0], look[2] = -look[2];
			heard();
			float secs = 0;
			while (secs < 30 && !(heard() >> SND_FOE_SHOT & 1)) { game_update(1.0f / 60, 1.0f / 60, feet, eye, look); secs += 1.0f / 60; }
			t[behind] = secs;
		}
#ifdef FAITHFUL // the PC game has no such pause
		CHECK(t[1] < t[0] + 0.1f, "first shot at %.2f s seen, %.2f s from behind", t[0], t[1]);
#else
		CHECK(t[1] > t[0] + 1.0f, "first shot at %.2f s seen, %.2f s from behind", t[0], t[1]);
#endif
	}

	{ // no jumps when the animation changes: every step between updates is small
		game_reset(FOES_PISTOLS);
		game_stress();
		float worst = 0;
		static float prev[3];
		int have = 0;
		for (int s = 0; s < 60 * 12; s++) {
			game_update(1.0f / 120, 1.0f / 60, feet, eye, ahead);
			if (!game_enemy(6, &fr, e, &eyaw, &ap)) break;
			PoseVtx a = m.pose[(size_t)fr.a * m.nv], b = m.pose[(size_t)fr.b * m.nv];
			float p[3] = {a.x + (b.x - a.x) * fr.mix, a.y + (b.y - a.y) * fr.mix, a.z + (b.z - a.z) * fr.mix};
			if (have) { float d = sqrtf((p[0]-prev[0])*(p[0]-prev[0]) + (p[1]-prev[1])*(p[1]-prev[1]) + (p[2]-prev[2])*(p[2]-prev[2])); if (d > worst) worst = d; }
			prev[0] = p[0]; prev[1] = p[1]; prev[2] = p[2]; have = 1;
		}
		CHECK(worst < 120, "largest one-step movement of a corner: %.0f mm", worst);
	}

	game_reset(FOES_PISTOLS);
	// shoot whoever is in sight, keeping out of harm's way by resetting nothing but the player's position
	int kills = 0, waves_checked = 0;
	for (int round = 0; round < 3000 && game_enemies_left(); round++) {
		game_update(0, 0, away, eye, ahead);
		for (int i = 0; i < 8; i++) {
			if (!game_enemy(i, &fr, e, &eyaw, &ap)) continue;
			float from[3] = {e[0] - sinf(eyaw) * 0.8f, e[1] + 1.2f, e[2] - cosf(eyaw) * 0.8f};
			float d[3] = {e[0] - from[0], 0, e[2] - from[2]}, len = hypotf(d[0], d[2]);
			d[0] /= len; d[2] /= len;
			int before = game_enemies_left();
			game_shoot(from, d);
			for (int s = 0; s < 30 && game_enemies_left() == before; s++) game_update(0.005f, 0.005f, away, eye, ahead);
			if (game_enemies_left() < before) { kills++; break; }
		}
		if (kills >= 3 && !waves_checked) {
			waves_checked = 1;
			for (int s = 0; s < 90; s++) game_update(1.0f / 60, 1.0f / 60, away, eye, ahead);
			CHECK(game_doors() == 0, "gates still shut after %d kills", kills);
		}
		int clear, c = game_vertices(v, head, &clear);
		if (c > MAX_DYN_VERTS - 100 - 32 * GLOW_VERTS) { CHECK(0, "vertex buffer %d", c); break; }
	}
	CHECK(kills == 8, "%d of 8 enemies can be shattered", kills);

	{ // a fresh shot has a bullet, a solid core and a see-through sleeve
		int clear;
		game_reset(FOES_OFF);
		float fw[3] = {0, 0, 1};
		game_shoot(head, fw);
		game_update(0.02f, 0.02f, away, eye, ahead);
		int c = game_vertices(v, head, &clear);
		CHECK(clear == 36 && c == (int)m.bullet_nv + 36, "bullet and trail: %d vertices, %d see-through", c, clear);
	}

	{ // the trail stays where the bullet stopped, then fades away
		int clear;
		game_reset(FOES_OFF);
		float fw[3] = {0, 0, 1};
		game_shoot(head, fw);
		int steps = 0, last = 0;
		for (; steps < 2000; steps++) { // until the bullet itself is gone
			game_update(0.01f, 0.01f, away, eye, ahead);
			int c = game_vertices(v, head, &clear);
			if (c == clear) break;
		}
		CHECK(steps < 2000 && clear == 36, "bullet stopped, trail left behind: %d see-through", clear);
		int first = 0;
		for (int i = 0; i < clear; i++) if (v[i].a > first) first = v[i].a;
		for (int s = 0; s < 15; s++) game_update(0.01f, 0.01f, away, eye, ahead);
		game_vertices(v, head, &clear);
		for (int i = 0; i < clear; i++) if (v[i].a > last) last = v[i].a;
		CHECK(clear == 36 && last > 0 && last < first, "trail fading: alpha %d to %d", first, last);
		for (int s = 0; s < 30; s++) game_update(0.01f, 0.01f, away, eye, ahead);
		game_vertices(v, head, &clear);
		CHECK(clear == 0, "trail gone afterwards");
	}

	{ // turning to face you: at a human speed, one foot at a time, the planted one fixed
		game_reset(FOES_PISTOLS);
		Pose was_pose;
		float at[3], was_yaw, ap, fastest = 0, slid = 0;
		int steps = 0, both = 0;
		game_enemy(0, &was_pose, at, &was_yaw, &ap);
		for (int n = 0; n < 600; n++) { // walk a circle round him
			float a = n * 0.01f, you[3] = {at[0] + 3 * sinf(a), at[1], at[2] + 3 * cosf(a)}, now_at[3], yaw;
			Pose q;
			game_update(1.0f / 60, 1.0f / 60, you, eye, ahead);
			if (!game_enemy(0, &q, now_at, &yaw, &ap)) break;
			float d = fabsf(remainderf(yaw - was_yaw, 6.2831853f));
			fastest = fmaxf(fastest, d * 60);
			int still = hypotf(now_at[0] - at[0], now_at[2] - at[2]) < 1e-4f;
			for (int k = 0; k < 2; k++)
				if (still && !q.leg[2 + k] && !was_pose.leg[2 + k] && q.a == was_pose.a)
					slid = fmaxf(slid, fabsf(remainderf(yaw + q.leg[k] - was_yaw - was_pose.leg[k], 6.2831853f)));
			steps += (q.leg[2] > 0.05f) || (q.leg[3] > 0.05f);
			both += q.leg[2] > 0 && q.leg[3] > 0;
			was_yaw = yaw; was_pose = q; memcpy(at, now_at, 12);
		}
		CHECK(fastest <= 4.01f, "turns at most %.2f rad/s", fastest);
		CHECK(steps > 0 && !both, "lifts its feet (%d frames), never both", steps);
		CHECK(slid < 0.11f, "a foot on the ground turns at most %.3f rad a frame", slid);
	}

	{ // the ending: SUPER and HOT in real time, and the pyramid
		game_reset(FOES_PISTOLS);
		game_stress();
		for (int n = 0; n < 60; n++) game_update(0, 1.0f / 60, away, eye, ahead);
		SoundEvent ev[MAX_SOUNDS];
		for (int i = 0; i < 8; i++) game_break(i, head);
		game_sounds(ev);
		float t = 0, said[6];
		int words = 0, order_ok = 1, last_at[3] = {0};
		(void)last_at;
		while (t < 6 && words < 5) {
			game_update(0.0005f, 1.0f / 60, away, eye, ahead);
			t += 1.0f / 60;
			int k = game_sounds(ev);
			for (int i = 0; i < k; i++)
				if (ev[i].kind == SND_SUPER || ev[i].kind == SND_HOT) {
					if (ev[i].kind != (words % 2 ? SND_HOT : SND_SUPER)) order_ok = 0;
					said[words++] = t;
				}
		}
		CHECK(words == 5 && order_ok, "SUPER HOT SUPER HOT SUPER: %d words", words);
		CHECK(fabsf(said[1] - said[0] - 1.65f) < 0.05f && fabsf(said[2] - said[1] - 1) < 0.05f && fabsf(said[4] - said[3] - 1) < 0.05f,
		      "word gaps %.2f %.2f %.2f s", said[1] - said[0], said[2] - said[1], said[4] - said[3]);
		float far_off[3] = {1000, 0, 1000};
		CHECK(!game_grab(far_off, ahead), "cannot take it from far away");
		int took = 0;
		for (int x = -80; x <= 80 && !took; x++)
			for (int z = -80; z <= 80 && !took; z++) {
				float p[3] = {feet[0] + x * 0.25f, feet[1], feet[2] + z * 0.25f};
				for (int a = 0; a < 8 && !took; a++) {
					float look[3] = {sinf(a * 0.785f), 0, cosf(a * 0.785f)};
					took = game_grab(p, look);
				}
			}
		CHECK(took && game_ending() == 0 && game_taken() == 0, "pyramid taken, words stop");
		game_reset(FOES_PISTOLS);
		CHECK(game_ending() == 0 && game_taken() < 0, "a new game clears the ending");
		// every way of reaching out and touching it takes it
		static const int with[5] = {IT_PISTOL, IT_SHOTGUN, IT_FIST, IT_KATANA, IT_BOTTLE};
		static const char *how[5] = {"a pistol shot", "a shotgun blast", "a punch", "a katana swing", "a thrown bottle"};
		for (int w = 0; w < 5; w++) {
			game_loadout(with[w], false, feet, 0);
			game_reset(FOES_PISTOLS);
			game_stress();
			for (int n = 0; n < 60; n++) game_update(0, 1.0f / 60, away, eye, ahead);
			for (int i = 0; i < 8; i++) game_break(i, head);
			for (int n = 0; n < 60; n++) game_update(0.0005f, 1.0f / 60, away, eye, ahead);
			const float *p = game_prize();
			float gun = w < 2 ? 4.0f : 1.2f, from[3] = {p[0], p[1] + 0.2f, p[2] + gun}, to[3] = {0, -0.2f, -gun};
			float len = sqrtf(to[1] * to[1] + to[2] * to[2]);
			to[1] /= len; to[2] /= len;
			if (w == 4) game_throw(from, to); else game_attack(from, to);
			for (int n = 0; n < 60 && game_taken() < 0; n++) {
				game_hands(1.0f / 60, from, to);
				game_update(1.0f / 60, 1.0f / 60, away, eye, ahead);
			}
			CHECK(game_taken() >= 0, "%s takes the pyramid", how[w]);
		}
		game_loadout(IT_FIST, false, feet, 0);
		game_reset(FOES_PISTOLS);
	}

	// stand still in the middle and let them come
	for (int mode = FOES_FISTS; mode <= FOES_PISTOLS; mode++) {
		game_reset(mode);
		float secs = 0;
		while (!game_player_hit() && secs < 60) { game_update(1.0f / 60, 1.0f / 60, feet, eye, ahead); secs += 1.0f / 60; }
		CHECK(game_player_hit(), "%s: standing still you are hit after %.1f s of game time", mode == FOES_FISTS ? "fists" : "pistols", secs);
	}

	// the second wave must be able to get inside through the gates
	float gz = (gate.az + gate.bz) / 2;
	float inside[3] = {feet[0], feet[1], feet[2]};
	int in = 0, outer = 0;
	game_reset(FOES_FISTS);
	for (int i = 0; i < 4; i++) game_break(i, head);
	for (int s = 0; s < 60 * 25; s++) game_update(1.0f / 60, 1.0f / 60, inside, -30, ahead); // stand out of reach
	for (int i = 0; i < 8; i++)
		if (sp[i].wave && game_enemy(i, &fr, e, &eyaw, &ap)) { outer++; in += e[2] < gz; printf("     outside enemy %d ended at %.1f %.1f\n", i, e[0], e[2]); }
	CHECK(game_doors() == 1 && in == outer && outer == 4, "second wave through the gates: %d of %d inside", in, outer);

	printf("%s\n", fails ? "FAILED" : "ALL PASSED");
	return fails != 0;
}
