#include <stdbool.h>
#include <string.h>
#include "st7789_text.h"
#include "st7789.h"
#include "font8x8_basic.h"
#include "hangul_font.h"

unsigned int st7789_text_utf8_next(const char **p) {
    unsigned char c = (unsigned char)**p;
    if (c < 0x80) { (*p)++; return c; }
    if ((c & 0xE0) == 0xC0 && (*p)[1]) {
        unsigned int cp = ((c & 0x1F) << 6) | ((unsigned char)(*p)[1] & 0x3F);
        *p += 2;
        return cp;
    }
    if ((c & 0xF0) == 0xE0 && (*p)[1] && (*p)[2]) {
        unsigned int cp = ((c & 0x0F) << 12) | (((unsigned char)(*p)[1] & 0x3F) << 6) |
                           ((unsigned char)(*p)[2] & 0x3F);
        *p += 3;
        return cp;
    }
    if ((c & 0xF8) == 0xF0 && (*p)[1] && (*p)[2] && (*p)[3]) {
        unsigned int cp = ((c & 0x07) << 18) | (((unsigned char)(*p)[1] & 0x3F) << 12) |
                           (((unsigned char)(*p)[2] & 0x3F) << 6) |
                           ((unsigned char)(*p)[3] & 0x3F);
        *p += 4;
        return cp;
    }
    (*p)++;
    return c; // malformed lead byte -- show it as-is rather than getting stuck
}

// Binary search over the sorted hangul_font table; returns NULL if `cp` isn't a Hangul
// syllable/compat-jamo codepoint we have a glyph for.
static const hangul_glyph_t *find_hangul_glyph(unsigned int cp) {
    int lo = 0, hi = HANGUL_FONT_COUNT - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (hangul_font[mid].codepoint == cp) return &hangul_font[mid];
        if (hangul_font[mid].codepoint < cp) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}

// Draws one 16x16 Hangul glyph (2 bytes/row, MSB first) scaled like draw_glyph below.
static void draw_hangul_glyph(int x0, int y0, const hangul_glyph_t *g, int scale, uint16_t fg,
                               uint16_t bg) {
    st7789_fill_rect(x0, y0, 16 * scale, 16 * scale, bg);
    for (int row = 0; row < 16; row++) {
        uint16_t bits = ((uint16_t)g->bitmap[row * 2] << 8) | g->bitmap[row * 2 + 1];
        int run_start = -1;
        for (int col = 0; col <= 16; col++) {
            bool on = col < 16 && (bits & (0x8000 >> col));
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

// Mixed ASCII/Hangul path: a Hangul glyph is 16x16 (2x an ASCII glyph's 8x8 in both
// dimensions), so every line must reserve the taller 16*scale height and ASCII glyphs are
// vertically centered within it to keep mixed-script lines looking aligned rather than
// top-heavy. Only used when the string actually contains a non-ASCII byte (see below) so
// pure-ASCII callers (the on-screen keyboard grid, status bar, etc.) keep their original
// tighter 8*scale line spacing unchanged.
static void draw_text_utf8(int x, int y, const char *text, int scale, uint16_t fg, uint16_t bg,
                            int wrap_width_px) {
    int cx = x, cy = y;
    int line_h = 16 * scale;
    const char *p = text;
    while (*p) {
        if (*p == '\n') { cx = x; cy += line_h; p++; continue; }
        const char *next = p;
        unsigned int cp = st7789_text_utf8_next(&next);
        const hangul_glyph_t *g = (cp >= 0x80) ? find_hangul_glyph(cp) : NULL;
        int w = g ? 16 * scale : 8 * scale;
        if (cx + w > x + wrap_width_px) { cx = x; cy += line_h; }
        if (g) {
            draw_hangul_glyph(cx, cy, g, scale, fg, bg);
        } else if (cp < 128) {
            st7789_fill_rect(cx, cy, w, line_h, bg); // clear the full line-height cell first
            draw_glyph(cx, cy + (line_h - 8 * scale) / 2, (unsigned char)cp, scale, fg, bg);
        } else {
            st7789_fill_rect(cx, cy, w, line_h, bg); // unsupported codepoint -> blank cell
        }
        cx += w;
        p = next;
    }
}

int st7789_text_codepoint_advance(unsigned int cp, int scale) {
    return find_hangul_glyph(cp) ? 16 * scale : 8 * scale;
}

int st7789_text_line_height(const char *text, int scale) {
    for (const char *p = text; *p; p++) {
        if ((unsigned char)*p >= 0x80) return 16 * scale;
    }
    return 8 * scale;
}

void st7789_draw_text(int x, int y, const char *text, int scale, uint16_t fg, uint16_t bg,
                       int wrap_width_px) {
    bool ascii_only = true;
    for (const char *p = text; *p; p++) {
        if ((unsigned char)*p >= 0x80) { ascii_only = false; break; }
    }
    if (!ascii_only) {
        draw_text_utf8(x, y, text, scale, fg, bg, wrap_width_px);
        return;
    }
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
