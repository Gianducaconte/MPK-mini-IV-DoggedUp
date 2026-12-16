#pragma once
#include <stdint.h>
void gfx_clear(uint16_t c);
void gfx_fill(int x, int y, int w, int h, uint16_t c);
int  gfx_char(int x, int y, char ch, int scale, uint16_t fg);
int  gfx_text(int x, int y, const char *t, int scale, uint16_t fg);
int  gfx_text_width(const char *t, int scale);
void gfx_text_center(int y, const char *t, int scale, uint16_t fg);
