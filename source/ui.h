// piOS look: drawn straight into a screen with the game's terminal font. Cells are 8 x 16.
#pragma once
#include <3ds.h>
#include <stdbool.h>

#define UI_WHITE 0xFFFFFF
#define UI_GREY 0x878787
#define UI_BLACK 0x000000
#define UI_RED   0xFF2020

void ui_begin(gfxScreen_t screen);   // choose the screen and clear it
void ui_end(void);
bool ui_picture(const char *path); // a whole top screen, drawn over what is there                   // push it to the display memory
int ui_cols(void);
void ui_fill(int x, int y, int w, int h, u32 color);
void ui_text(int col, int row, u32 color, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
void ui_mark(int col, int row, const char *text); // picked: black on white
void ui_center(int row, u32 color, const char *text);
void ui_frame(const char *title);    // the window border with the OS name in its foot
void ui_rule(int row);
void ui_small(int x, int y, char c, u32 color); // 5 x 8, placed by pixel
void ui_cells(const u8 *grid, const u8 *red); // 64 x 24 dithered blocks, how the walks see
void ui_big(int x, int y, char c, int scale, u32 color); // the 8 x 16 font, blown up
void ui_word(int which);             // 1 SUPER, 2 HOT, filling the screen
void ui_team(int top);               // TEAM SUPERHOT in block letters
