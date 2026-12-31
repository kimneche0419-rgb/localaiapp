// Minimal text rendering on top of st7789.c's fill_rect primitive, using the public-domain
// font8x8_basic bitmap font (see font8x8_basic.h for its own license header).
#pragma once
#include <stdint.h>

// Draws `text` starting at (x, y), wrapping to the next line (line height = 8*scale px) once a
// line would exceed `wrap_width_px`. Does not clear the area first -- call st7789_fill_rect
// yourself first if you want a fresh background. Characters outside the printable ASCII range
// (font8x8_basic only covers U+0000-U+007F) are skipped, not drawn as garbage.
void st7789_draw_text(int x, int y, const char *text, int scale, uint16_t fg, uint16_t bg,
                       int wrap_width_px);
