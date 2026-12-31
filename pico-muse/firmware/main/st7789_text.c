#include <stdbool.h>
#include <string.h>
#include "st7789_text.h"
#include "st7789.h"
#include "font8x8_basic.h"

// Draws one 8x8 glyph at (x0, y0), each font pixel scaled to `scale` x `scale` screen pixels.
// Clears the whole glyph cell to `bg` first, then draws only the "on" bits in `fg` -- and
// coalesces horizontally-adjacent "on" bits into one fill_rect call per run instead of one call
// per pixel, since each fill_rect is a full SPI transaction (worst case still only ~3-4 runs per
// row for any letter, so ~30 calls per glyph at most).
static void draw_glyph(int x0, int y0, unsigned char c, int scale, uint16_t fg, uint16_t bg) {
    if (c >= 128) return; // font8x8_basic only covers U+0000-U+007F
    st7789_fill_rect(x0, y0, 8 * scale, 8 * scale, bg);
    for (int row = 0; row < 8; row++) {
        unsigned char bits = (unsigned char)font8x8_basic[c][row];
        int run_start = -1;
        for (int col = 0; col <= 8; col++) {
            bool on = col < 8 && (bits & (1 << col));
            if (on && run_start == -1) {
                run_start = col;
            } else if (!on && run_start != -1) {
                st7789_fill_rect(x0 + run_start * scale, y0 + row * scale,
                                  (col - run_start) * scale, scale, fg);
                run_start = -1;
            }
        }
    }
}

void st7789_draw_text(int x, int y, const char *text, int scale, uint16_t fg, uint16_t bg,
                       int wrap_width_px) {
    int cx = x, cy = y;
    int advance = 8 * scale;
    for (const char *p = text; *p; p++) {
        if (*p == '\n' || cx + advance > x + wrap_width_px) {
            cx = x;
            cy += advance;
            if (*p == '\n') continue;
        }
        draw_glyph(cx, cy, (unsigned char)*p, scale, fg, bg);
        cx += advance;
    }
}
