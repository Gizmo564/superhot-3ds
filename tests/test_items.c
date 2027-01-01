// gcc -O2 -Wall -Isource tests/test_items.c source/world.c source/sound.c -lm -o /tmp/test_items && /tmp/test_items romfs
#include "world.h"
#include "sound.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int fails;
#define CHECK(ok, ...) do { int ok_ = (ok); printf("%s ", ok_ ? "pass" : "FAIL"); printf(__VA_ARGS__); printf("\n"); if (!ok_) fails++; } while (0)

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

	float head_[3] = {feet[0], feet[1] + eye, feet[2]}, away[3] = {feet[0], feet[1] - 50, feet[2]};
	float e[3], eyaw, ap;
	Pose po;
	static ItemDraw draws[MAX_ITEM_DRAWS];
	float dt = 1.0f / 60;
	const float fwd0[3] = {0, 0, 1};
	(void)fwd0;

	// weapons: ammo runs out, then it clicks
	game_loadout(IT_PISTOL, false, feet, 0);
	game_reset(FOES_OFF);
	float up[3] = {0, 1, 0};
	int ammo = game_player()->ammo, shots = 0;
	CHECK(ammo >= 4 && ammo <= 5, "pistol starts with %d", ammo);
	for (int i = 0; i < 600 && game_player()->ammo > 0; i++) { shots += game_attack(head_, up); game_hands(dt, head_, up); }
	CHECK(shots == ammo && game_player()->ammo == 0, "fired %d times and is empty", shots);
	for (int i = 0; i < 60; i++) game_hands(dt, head_, up);
	(void)heard(); game_attack(head_, up);
	CHECK((heard() & 1u << SND_EMPTY) && game_player()->held == IT_PISTOL, "empty gun clicks once");
	for (int i = 0; i < 20; i++) { game_hold(dt, head_, up); game_hands(dt, head_, up); }
	CHECK(game_player()->held == IT_PISTOL, "holding the button does not throw it");

	// a tap of the rifle is one shot; holding goes on firing
	game_loadout(IT_RIFLE, false, feet, 0);
	game_reset(FOES_OFF);
	ammo = game_player()->ammo;
	game_attack(head_, up);
	for (int i = 0; i < 9; i++) { game_hold(dt, head_, up); game_hands(dt, head_, up); } // 0.15 s
	for (int i = 0; i < 60; i++) game_hands(dt, head_, up);
	CHECK(game_player()->ammo == ammo - 1, "tap fires one (%d of %d left)", game_player()->ammo, ammo);
	game_attack(head_, up);
	for (int i = 0; i < 60; i++) { game_hold(dt, head_, up); game_hands(dt, head_, up); }
	CHECK(game_player()->ammo < ammo - 4, "held for a second fires many (%d left)", game_player()->ammo);

	// cooldowns are game time: with time standing still a second shot never comes
	game_loadout(IT_PISTOL, false, feet, 0);
	game_reset(FOES_OFF);
	CHECK(game_attack(head_, up) && game_shift() > 0, "a shot lets time move");
	for (int i = 0; i < 600; i++) game_hands(0, head_, up);
	CHECK(!game_attack(head_, up), "no second shot until time has passed");
	for (int i = 0; i < 40; i++) game_hands(dt, head_, up);
	CHECK(game_attack(head_, up), "and then there is");

	// bottles are thrown by attacking; the katana goes faster than the rest
	game_loadout(IT_BOTTLE, false, feet, 0);
	game_reset(FOES_OFF);
	CHECK(game_attack(head_, up) && game_player()->held == IT_FIST, "attack throws the bottle");
	game_loadout(IT_PISTOL, false, feet, 0);
	game_reset(FOES_OFF);
	int had = game_player()->ammo;

	// throwing leaves you bare-handed and the gun lands somewhere you can take it back
	float level_[3] = {0, 0.1f, -1};
	CHECK(game_throw(head_, level_) && game_player()->held == IT_FIST, "threw the pistol");
	for (int i = 0; i < 600; i++) game_update(dt, dt, away, eye, level_);
	CHECK(game_item_count(IT_PISTOL) == 1, "it is lying in the level");
	int nd = game_items(draws);
	for (int i = 0; i < nd; i++)
		if (draws[i].kind == IT_PISTOL) {
			float at[3] = {draws[i].rows[3], draws[i].rows[7], draws[i].rows[11]}, g2;
			CHECK(world_ground(at, &g2) && at[1] - g2 < 0.2f, "on the floor at %.2f (floor %.2f)", at[1], g2);
			float by[3] = {at[0], at[1] + 1.5f, at[2] + 0.8f}, look[3] = {0, -1.5f, -0.8f}, len = 1.7f;
			for (int k = 0; k < 3; k++) look[k] /= len;
			CHECK(game_target(by, look) >= 0 && game_player()->target == IT_PISTOL, "looking down at it offers it");
			CHECK(game_take(by, look) && game_player()->held == IT_PISTOL && game_player()->ammo == had, "taken back with the same rounds");
		}

	// every kind can be laid out, taken, thrown; bottles break
	game_loadout(IT_FIST, true, feet, 0);
	game_reset(FOES_OFF);
	for (int k = IT_PISTOL; k <= IT_VASE; k++) CHECK(game_item_count(k) >= 1, "kind %d is laid out (%d)", k, game_item_count(k));
	game_loadout(IT_BOTTLE, false, feet, 0);
	game_reset(FOES_OFF);
	game_throw(head_, level_);
	(void)heard();
	unsigned bits = 0;
	for (int i = 0; i < 600; i++) { game_update(dt, dt, away, eye, level_); bits |= heard(); }
	CHECK(game_item_count(IT_BOTTLE) == 0 && (bits & 1u << SND_BREAK), "a thrown bottle breaks");

	// against an enemy: put one in front and try each thing
	const char *names[] = {"fist", "pistol", "shotgun", "rifle", "katana", "bat", "bottle", "vase"};
	for (int k = 0; k <= IT_VASE; k++) {
		game_loadout(k, false, feet, 0);
		game_reset(FOES_PISTOLS);
		game_enemy(0, &po, e, &eyaw, &ap);
		float me[3] = {e[0], e[1] + eye, e[2]}, dir[3] = {0, -0.15f, 0};
		// find a clear side to stand on
		for (int a = 0; a < 16; a++) {
			float x = cosf(a * 0.3927f), z = sinf(a * 0.3927f), chest[3] = {e[0], e[1] + 1.3f, e[2]}, d[3] = {x, 0, z};
			if (world_ray(chest, d, 1.5f, 0) >= 1.5f) { me[0] = e[0] + x * 1.2f; me[2] = e[2] + z * 1.2f; dir[0] = -x; dir[2] = -z; break; }
		}
		int before = game_enemies_left(), hits = 0;
		for (hits = 1; hits <= 4 && game_enemies_left() == before; hits++) {
			float len = sqrtf(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]), aim[3] = {dir[0] / len, dir[1] / len, dir[2] / len};
			game_attack(me, aim);
			for (int i = 0; i < 40; i++) { game_hands(dt, me, dir); game_update(dt * 0.05f, dt, away, eye, dir); }
			if (k == IT_BOTTLE || k == IT_VASE) break;
		}
		int dropped = game_item_count(IT_PISTOL);
		if (k == IT_BOTTLE || k == IT_VASE) CHECK(game_enemies_left() == before && dropped == 1 && game_player()->held == IT_FIST, "%s: stuns, disarms and breaks", names[k]);
		else CHECK(game_enemies_left() == before - 1 && dropped == 1, "%s: down after %d, and drops his pistol", names[k], hits - 1 + 0);
	}

	// the bat loses a chunk with each blow, and the stub is thrown
	game_loadout(IT_BAT, false, feet, 0);
	game_reset(FOES_PISTOLS);
	{
		int hits = 0;
		for (int n = 0; n < 4; n++) {
			game_enemy(n, &po, e, &eyaw, &ap);
			for (int a = 0; a < 16; a++) {
				float x = cosf(a * 0.3927f), z = sinf(a * 0.3927f), chest[3] = {e[0], e[1] + 1.3f, e[2]}, d[3] = {x, 0, z};
				if (world_ray(chest, d, 1.5f, 0) < 1.5f) continue;
				float me[3] = {e[0] + x * 1.2f, e[1] + eye, e[2] + z * 1.2f}, dir[3] = {-x, -0.1f, -z};
				hits += game_attack(me, dir);
				for (int i = 0; i < 40; i++) game_hands(dt, me, dir);
				break;
			}
		}
		CHECK(hits == 4 && game_player()->ammo == 0 && game_player()->held == IT_BAT, "four blows wear it to the stub (%d, %d left)", hits, game_player()->ammo);
		CHECK(!game_attack(head_, up) || game_player()->held == IT_FIST, "the next attack throws it");
	}

	// with nobody in reach the bat and fists do not move
	game_loadout(IT_BAT, false, feet, 0);
	game_reset(FOES_OFF);
	CHECK(!game_attack(head_, up) && game_player()->anim < 0, "no swing at thin air");

	// a disarmed enemy goes for a gun that is nearer than you are
	game_loadout(IT_FIST, false, feet, 0);
	game_reset(FOES_FISTS);
	{
		game_enemy(0, &po, e, &eyaw, &ap);
		float p[3] = {e[0], e[1] + 0.5f, e[2]};
		game_place_item(IT_PISTOL, p);
		for (int i = 0; i < 10; i++) game_update(dt, dt, away, eye, up);
		CHECK(game_item_count(IT_PISTOL) <= 1, "gun placed");
		float far[3] = {e[0] + 30, e[1], e[2]};
		for (int i = 0; i < 120 && game_item_count(IT_PISTOL); i++) game_update(dt, dt, far, eye, up);
		CHECK(game_item_count(IT_PISTOL) == 0, "he picks it up");
	}

	// a thrown gun stuns and knocks the gun loose
	game_loadout(IT_PISTOL, false, feet, 0);
	game_reset(FOES_PISTOLS);
	game_enemy(0, &po, e, &eyaw, &ap);
	for (int a = 0; a < 16; a++) {
		float x = cosf(a * 0.3927f), z = sinf(a * 0.3927f), chest[3] = {e[0], e[1] + 1.3f, e[2]}, d[3] = {x, 0, z};
		if (world_ray(chest, d, 3, 0) < 3) continue;
		float me[3] = {e[0] + x * 2.5f, e[1] + eye, e[2] + z * 2.5f}, dir[3] = {-x, -0.12f, -z};
		game_throw(me, dir);
		float back = 0, was[3] = {e[0], e[1], e[2]}, now[3], face;
		for (int i = 0; i < 40; i++) { game_update(dt, dt, away, eye, dir); if (game_enemy(0, &po, now, &face, &ap)) back = fmaxf(back, hypotf(now[0] - was[0], now[2] - was[2])); }
		CHECK(back > 0.05f, "thrown gun knocks him back (%.2f m)", back);
		CHECK(game_enemies_left() == 8 && game_item_count(IT_PISTOL) == 2, "he lives; two pistols are now loose (%d)", game_item_count(IT_PISTOL));
		break;
	}

	// Bullet.HandleCollision: a bullet breaks what lies or flies in its way
	game_loadout(IT_PISTOL, false, feet, 0);
	game_reset(FOES_OFF);
	{
		float me[3] = {feet[0], feet[1] + eye, feet[2]}, d[3] = {0, 0, -1};
		for (int a = 0; a < 16; a++) {
			d[0] = cosf(a * 0.3927f); d[2] = sinf(a * 0.3927f);
			if (world_ray(me, d, 6, 0) >= 6) break;
		}
		float p[3] = {me[0] + d[0] * 3, me[1] - 0.06f, me[2] + d[2] * 3};
		game_place_item(IT_BOTTLE, p); // placed on the floor: aim down at it
		float low[3] = {d[0] * 3, g - me[1] + 0.06f, d[2] * 3}, len = sqrtf(low[0] * low[0] + low[1] * low[1] + low[2] * low[2]);
		for (int k = 0; k < 3; k++) low[k] /= len;
		game_attack(me, low);
		for (int i = 0; i < 90; i++) game_update(dt, dt, feet, eye, d), game_hands(dt, me, d);
		CHECK(game_item_count(IT_BOTTLE) == 0, "a shot breaks a bottle on the floor");
	}

	// every kind of enemy attacks you
	for (int mode = FOES_FISTS; mode < FOES_COUNT; mode++) {
		game_loadout(IT_FIST, false, feet, 0);
		game_reset(mode);
		int t = 0;
		for (; t < 60 * 40 && !game_player_hit(); t++) game_update(dt, dt, feet, eye, level_);
		CHECK(game_player_hit(), "enemy mode %d reaches you after %.1f s", mode, t * dt);
		CHECK(game_items(draws) <= MAX_ITEM_DRAWS, "draw list fits");
		static Vtx v[MAX_DYN_VERTS];
		int clear, nv = game_vertices(v, head_, &clear);
		CHECK(nv < MAX_DYN_VERTS - 8000, "moving geometry %d", nv);
	}
	printf("%s\n", fails ? "SOME FAILED" : "all passed");
	return fails != 0;
}
