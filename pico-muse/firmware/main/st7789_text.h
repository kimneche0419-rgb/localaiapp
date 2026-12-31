// Minimal text rendering on top of st7789.c's fill_rect primitive. ASCII uses the
// public-domain font8x8_basic bitmap font; any UTF-8 text containing Hangul (compatibility
// jamo U+3131-U+3163, or modern syllables U+AC00-U+D7A3) renders those as 16x16 glyphs from
// hangul_font.h (subset of GNU Unifont, dual-licensed GPLv2+-with-font-exception / SIL OFL 1.1).
#pragma once
#include <stdbool.h>
#include <stdint.h>

// Draws `text` starting at (x, y), wrapping to the next line once it would exceed
// `wrap_width_px`. Line height is 8*scale px for pure-ASCII strings, or 16*scale px (to fit
// the taller Hangul glyphs) for any string containing a UTF-8 multi-byte sequence -- see
// st7789_text_line_height() to compute this yourself for layout math. Does not clear the area
// first -- call st7789_fill_rect yourself first if you want a fresh background. Codepoints
// with no glyph available (anything outside ASCII + the Hangul ranges above) render as a
// blank cell rather than garbage.
void st7789_draw_text(int x, int y, const char *text, int scale, uint16_t fg, uint16_t bg,
                       int wrap_width_px);

// Returns the line height (in px) that st7789_draw_text will use for `text` at this `scale`:
// 16*scale if it contains any non-ASCII (UTF-8) byte, 8*scale otherwise. Callers that need to
// reserve vertical space for text before/while drawing it (status bars, transcript areas)
// should call this instead of hardcoding 8*scale now that Hangul text can appear.
int st7789_text_line_height(const char *text, int scale);

// Decodes one UTF-8 codepoint starting at *p and advances *p past it -- the same decoder
// st7789_draw_text uses internally, exposed so callers doing their own text layout math (e.g.
// pre-truncating a string to fit a pixel budget) stay consistent with how it will actually be
// drawn/wrapped.
unsigned int st7789_text_utf8_next(const char **p);

// The horizontal advance (in px) st7789_draw_text gives this codepoint at this scale: 16*scale
// if it's a Hangul glyph (see st7789_draw_text's doc comment for the covered ranges), 8*scale
// for ASCII or any other codepoint with no glyph available (those render as a blank cell that
// size, not zero-width -- so layout math doesn't need a separate "unsupported" case).
int st7789_text_codepoint_advance(unsigned int cp, int scale);
