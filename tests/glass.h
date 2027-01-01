// the pane ranges from glass.bin; returns how many, and in *end the collision triangles they take up
static int read_glass(const char *path, uint32_t range[][2], uint32_t *end) {
	FILE *f = fopen(path, "rb");
	uint32_t n = 0, h[6];
	*end = 0;
	if (!f || fread(&n, 4, 1, f) != 1 || n > MAX_PANES) exit(1);
	for (uint32_t k = 0; k < n; k++) {
		if (fread(range[k], 4, 2, f) != 2 || fread(h, 4, 6, f) != 6) exit(1); // then the drawn pane: skip it
		fseek(f, (long)h[4] * 16 + ((h[5] * 2 + 3) & ~3u), SEEK_CUR);
		*end = range[k][0] + range[k][1];
	}
	fclose(f);
	return n;
}
