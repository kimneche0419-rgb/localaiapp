// Composes individual jamo (consonant/vowel) key presses into Hangul syllable blocks, the way
// a real Korean IME does: pressing a consonant then a vowel merges into one syllable glyph
// live as you type; a following valid final consonant attaches to it; a following vowel after
// that detaches the final consonant to start the next syllable (e.g. typing "jo"+"h"+"a" shows
// "조" then "좋" then detaches the "ㅎ" to read "조"+"하" in progress) -- the same behavior
// any standard 2-bulsik Korean keyboard has, just driven by joystick cell selection instead of
// physical keys.
#pragma once
#include <stdbool.h>

typedef struct {
    int l; // choseong (lead consonant) index 0-18, or -1 if none pending
    int v; // jungseong (vowel) index 0-20, or -1 if none pending
    int t; // jongseong (final consonant) index 1-27, or -1 if none pending
} hangul_ime_t;

typedef struct {
    unsigned int finalized[2]; // codepoint(s) that should be appended to the caller's output
                                // buffer now, in order; 0 in a slot means "unused"
    int n_finalized;           // 0, 1, or 2
} hangul_ime_result_t;

void hangul_ime_reset(hangul_ime_t *ime);

// Feed one jamo selection from the Korean keyboard grid (by index into the fixed 19-consonant
// or 21-vowel display order -- see hangul_ime.c's CHOSEONG_DISPLAY/JUNGSEONG_DISPLAY).
hangul_ime_result_t hangul_ime_input_consonant(hangul_ime_t *ime, int consonant_idx);
hangul_ime_result_t hangul_ime_input_vowel(hangul_ime_t *ime, int vowel_idx);

// Flushes whatever syllable is mid-composition into a result (for Send/mode-switch boundaries),
// clearing the state. n_finalized is 0 if nothing was pending.
hangul_ime_result_t hangul_ime_finalize(hangul_ime_t *ime);

// Steps composition one unit backward for Backspace: true if it consumed the backspace (caller
// should NOT also delete a character from its own finalized text buffer this press); false if
// there was nothing pending (caller should fall back to its normal backspace behavior).
bool hangul_ime_backspace(hangul_ime_t *ime);

// The in-progress glyph to show right now (a standalone jamo or a composed syllable), 0 if
// nothing is pending.
unsigned int hangul_ime_preview_cp(const hangul_ime_t *ime);

// Fixed display order for the two keyboard grids (19 consonants, 21 vowels), exposed so the
// UI can build its on-screen grid from the same source of truth as the composer.
extern const unsigned int HANGUL_CONSONANTS[19];
extern const unsigned int HANGUL_VOWELS[21];
