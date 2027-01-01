// The game's loading card: a white CRT crossed by dark bars, comb stripes and dotted strips.
// Rows are measured off the original's screen, here in 240ths of the screen height.
#pragma once

#define CRT_TIME 1.6f // seconds it stays up as a level loads (the original holds it for about 3.5)
// In order, as a fraction of that: bars over the picture in a narrowed tube, the white card, then the
// bars over the picture again as the tube opens out.
#define CRT_IN 0.15f
#define CRT_OUT 0.80f
// How far the rows have scrolled up. Measured from a recording of the original: about nine tenths of the
// screen's height a second, in steps 24 times a second, wrapping round; it holds still briefly near the end.
static inline int crt_roll(float left) {
	float t = CRT_TIME - left;
	if (t > CRT_TIME * 0.62f && t < CRT_TIME * CRT_OUT) t = CRT_TIME * 0.62f;
	return 226 - (int)(t * 24) * 9 % 226;
}
enum { CRT_BAR, CRT_COMB, CRT_FAINT, CRT_DOTS };
static const struct { short y, h, kind; } crtRows[] = {
	{20, 8, CRT_BAR}, {35, 4, CRT_BAR}, {54, 4, CRT_BAR}, {64, 4, CRT_BAR}, {73, 4, CRT_BAR},
	{83, 10, CRT_COMB}, {93, 4, CRT_BAR}, {112, 3, CRT_BAR}, {121, 19, CRT_FAINT}, {140, 10, CRT_COMB},
	{150, 10, CRT_DOTS}, {160, 9, CRT_COMB}, {169, 4, CRT_BAR}, {178, 20, CRT_FAINT}, {207, 5, CRT_BAR},
	{216, 5, CRT_BAR}, {225, 7, CRT_FAINT},
};
