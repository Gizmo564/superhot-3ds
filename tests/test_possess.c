// swapping bodies: your weapon stays with the old body, the new one's is thrown, empty
// cc -O2 -DFAITHFUL -Isource tests/test_possess.c source/sound.c source/nav.c -lm -o /tmp/t && /tmp/t
#include "../source/world.c"
static int fails;
static void check(bool ok, const char *what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); fails += !ok; }
int main(void) {
	static Model m; // no shapes: only the rules are tested
	static Range shard[1];
	static Clip clip[CLIP_COUNT];
	static float hand[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
	static PoseVtx pose[1];
	static const Gate gate;
	m.shard = shard; m.clip = clip; m.hand = hand; m.pose = pose; m.nframes = 1;
	for (int i = 0; i < CLIP_COUNT; i++) clip[i] = (Clip){0, 1, 1};
	game_init(&m, NULL, 0, &gate);
	int mine[3] = {IT_PISTOL, IT_BOTTLE, IT_KATANA}, his[3] = {IT_SHOTGUN, IT_RIFLE, IT_FIST};
	for (int k = 0; k < 3; k++) {
		memset(item, 0, sizeof item); memset(enemy, 0, sizeof enemy);
		int his_weapon = his[k];
		nspawn = 1; enemy[0].alive = enemy[0].present = true; enemy[0].appear = 1; enemy[0].weapon = his_weapon; enemy[0].p[2] = -5; enemy[0].yaw = 0;
		me = (Player){.held = mine[k], .ammo = 3, .target = -1, .swing = -1, .anim = -1};
		swap_wait = 0; hit = false; quiet = false; swap_rule = 1; finale = headshot = false; again = true;
		float feet[3] = {0}, eye[3] = {0, 1.6f, 0}, fw[3] = {0, -0.08f, -1}, yaw;
		check(game_swap(feet, eye, fw, &yaw), "swapped");
		check(me.held == IT_FIST, "hands empty afterwards");
		int dropped = 0, thrown = 0, empty = 1;
		for (unsigned i = 0; i < sizeof item / sizeof *item; i++) {
			if (!item[i].live) continue;
			if (item[i].thrown) thrown = item[i].kind, empty = item[i].ammo == 0;
			else dropped = item[i].kind;
		}
		check(dropped == (mine[k] == IT_BOTTLE ? IT_FIST : mine[k]), "your weapon falls where the old body was");
		check(thrown == his_weapon && empty, "his is thrown, empty");
	}
	return fails != 0;
}
