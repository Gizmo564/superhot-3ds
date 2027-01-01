// cc -O2 -Isource tests/test_save.c source/save.c -o /tmp/test_save && /tmp/test_save
#include "save.h"
#include <stdio.h>

static int fails;
#define CHECK(ok, what) do { printf("%s %s\n", (ok) ? "pass" : "FAIL", what); fails += !(ok); } while (0)

int main(void) {
	const char *p = "/tmp/test.sav";
	remove(p);
	remove("/tmp/test.sav.bak");
	saves_load(p, 29);
	CHECK(!slots[0].used && slot_now == 0, "nothing saved yet");
	int32_t old = 12;
	FILE *f = fopen(p, "wb");
	fwrite(&old, 4, 1, f);
	fclose(f);
	saves_load(p, 29);
	CHECK(slots[0].used && slots[0].level == 12, "the old save becomes slot 1");
	save_pick(1);
	save_level(3);
	save_cleared(2);
	save_cleared(28);
	save_kills(9);
	save_kills(4);
	saves_write();
	saves_load(p, 29);
	CHECK(slot_now == 1 && slots[1].level == 3 && slots[1].best == 9, "slot 2 keeps its level and best");
	CHECK(save_has_cleared(1, 2) && save_has_cleared(1, 28) && !save_has_cleared(0, 2) && save_cleared_count(1) == 2, "cleared levels are per slot");
	CHECK(slots[0].level == 12, "slot 1 is untouched");
	save_pick(0);
	save_time(4, 30.5f); save_time(4, 41); save_time(5, 12);
	saves_load(p, 29);
	CHECK(save_best_time(4) == 30.5f && save_best_time(5) == 12 && save_best_time(6) == 0, "the fastest time is kept");
	save_level(7);
	f = fopen(p, "wb"); fclose(f); // the console went off in the middle of a write
	saves_load(p, 29);
	CHECK(slots[0].used && save_best_time(4) == 30.5f, "a cut-off file falls back to the one before");
	save_pick(1);
	save_erase(1);
	saves_load(p, 29);
	CHECK(!slots[1].used && slots[0].used, "erasing one leaves the others");
	printf(fails ? "FAILED\n" : "ALL PASSED\n");
	return fails != 0;
}
