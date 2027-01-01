// Plays romfs:/splash.bin, made by tools/splash.py: for each frame, the pixels that changed on each screen.
#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "splash.h"

void music_start(const char *name); // main.c
void music_stop(void);

#define HOLD_MS 600 // the finished picture stays up this long
#define TOP (400 * 240 * 3)
#define BOTTOM (320 * 240 * 3)

static u8 *load(long *size) {
	FILE *f = fopen("romfs:/splash.bin", "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	*size = ftell(f);
	rewind(f);
	u8 *data = *size > 12 ? malloc(*size) : NULL;
	if (data && fread(data, 1, *size, f) != (size_t)*size) free(data), data = NULL;
	fclose(f);
	return data;
}

// applies one screen's runs to the picture; returns where the next ones start, or NULL on a damaged file
static const u8 *apply(const u8 *at, const u8 *end, u8 *picture, u32 bytes) {
	u32 runs, first, count;
	if (end - at < 4) return NULL;
	memcpy(&runs, at, 4), at += 4;
	while (runs--) {
		if (end - at < 8) return NULL;
		memcpy(&first, at, 4), memcpy(&count, at + 4, 4), at += 8;
		if (first > bytes / 3 || count > bytes / 3 - first || (u32)(end - at) < count * 3) return NULL;
		memcpy(picture + first * 3, at, count * 3), at += count * 3;
	}
	return at;
}

void splash_play(void) {
	long size;
	u8 *data = load(&size), *top = calloc(1, TOP), *bottom = calloc(1, BOTTOM);
	u32 frames = 0, rate = 0, shown = 0;
	if (data && !memcmp(data, "SPL1", 4)) memcpy(&frames, data + 4, 4), memcpy(&rate, data + 8, 4);
	if (top && bottom && rate) {
		const u8 *at = data + 12, *end = data + size;
		music_start("splash");
		u64 start = osGetTime();
		while (aptMainLoop()) {
			hidScanInput();
			if (hidKeysDown() & (KEY_A | KEY_B | KEY_START)) break;
			u64 ms = osGetTime() - start;
			if (ms > (u64)frames * 1000 / rate + HOLD_MS) break;
			for (u32 due = ms * rate / 1000; at && shown < frames && shown <= due; shown++) {
				at = apply(at, end, top, TOP);
				if (at) at = apply(at, end, bottom, BOTTOM);
			}
			if (!at) break;
			memcpy(gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL), top, TOP);
			memcpy(gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL), bottom, BOTTOM);
			gfxFlushBuffers();
			gfxScreenSwapBuffers(GFX_TOP, false);
			gspWaitForVBlank();
		}
		music_stop();
	}
	free(data), free(top), free(bottom);
}
