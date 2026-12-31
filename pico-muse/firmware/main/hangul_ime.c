#include "hangul_ime.h"
#include <stddef.h>

// Hangul Compatibility Jamo codepoints (U+3131-U+3163), in the exact order Unicode defines
// the Choseong (L) and Jungseong (V) conjoining-jamo blocks -- so index i here is also index i
// in the composition formula below, no separate translation table needed.
const unsigned int HANGUL_CONSONANTS[19] = {
    0x3131, 0x3132, 0x3134, 0x3137, 0x3138, 0x3139, 0x3141, 0x3142, 0x3143, 0x3145,
    0x3146, 0x3147, 0x3148, 0x3149, 0x314A, 0x314B, 0x314C, 0x314D, 0x314E,
};
const unsigned int HANGUL_VOWELS[21] = {
    0x314F, 0x3150, 0x3151, 0x3152, 0x3153, 0x3154, 0x3155, 0x3156, 0x3157, 0x3158,
    0x3159, 0x315A, 0x315B, 0x315C, 0x315D, 0x315E, 0x315F, 0x3160, 0x3161, 0x3162, 0x3163,
};

// Maps a choseong index (0-18, same order as HANGUL_CONSONANTS) to the Unicode jongseong (T)
// index it forms as a simple final consonant, or -1 if that consonant has no single-letter
// final (ㄸ, ㅃ, ㅉ never appear as a syllable's final sound). Deliberately does not support
// compound finals (ㄳ, ㄵ, ㄺ, etc.) -- those would need a second consonant layer on top of this
// composer; single finals cover the large majority of real Korean text.
static const int CHOSEONG_TO_JONGSEONG[19] = {
    1, 2, 4, 7, -1, 8, 16, 17, -1, 19, 20, 21, 22, -1, 23, 24, 25, 26, 27,
};

static int jongseong_to_choseong(int t) {
    for (int i = 0; i < 19; i++) {
        if (CHOSEONG_TO_JONGSEONG[i] == t) return i;
    }
    return -1;
}

#define SBASE 0xAC00U

static unsigned int compose(int l, int v, int t) {
    int t_index = t >= 0 ? t : 0;
    return SBASE + (unsigned int)((l * 21 + v) * 28 + t_index);
}

void hangul_ime_reset(hangul_ime_t *ime) { ime->l = ime->v = ime->t = -1; }

unsigned int hangul_ime_preview_cp(const hangul_ime_t *ime) {
    if (ime->l < 0 && ime->v < 0) return 0;
    if (ime->v < 0) return HANGUL_CONSONANTS[ime->l]; // standalone consonant, no vowel yet
    if (ime->l < 0) return HANGUL_VOWELS[ime->v];      // standalone vowel (shouldn't normally
                                                        // arise, but handle it safely)
    return compose(ime->l, ime->v, ime->t);
}

hangul_ime_result_t hangul_ime_finalize(hangul_ime_t *ime) {
    hangul_ime_result_t r = {0};
    unsigned int cp = hangul_ime_preview_cp(ime);
    if (cp != 0) { r.finalized[0] = cp; r.n_finalized = 1; }
    hangul_ime_reset(ime);
    return r;
}

hangul_ime_result_t hangul_ime_input_consonant(hangul_ime_t *ime, int idx) {
    hangul_ime_result_t r = {0};
    if (ime->l < 0 && ime->v < 0) {
        ime->l = idx;
        return r;
    }
    if (ime->v < 0) {
        // standalone consonant already pending, this one can't attach to it -> finalize, restart
        r = hangul_ime_finalize(ime);
        ime->l = idx;
        return r;
    }
    if (ime->t < 0) {
        int t_idx = CHOSEONG_TO_JONGSEONG[idx];
        if (t_idx >= 0) { ime->t = t_idx; return r; } // attaches as this syllable's final
        r = hangul_ime_finalize(ime);
        ime->l = idx;
        return r;
    }
    // l+v+t already complete -> finalize, start fresh
    r = hangul_ime_finalize(ime);
    ime->l = idx;
    return r;
}

hangul_ime_result_t hangul_ime_input_vowel(hangul_ime_t *ime, int idx) {
    hangul_ime_result_t r = {0};
    if (ime->l < 0 && ime->v < 0) {
        // no consonant at all yet -- a vowel can't start a syllable, show it standalone
        r.finalized[0] = HANGUL_VOWELS[idx];
        r.n_finalized = 1;
        return r;
    }
    if (ime->v < 0) {
        ime->v = idx; // consonant + this vowel -> composed syllable preview
        return r;
    }
    if (ime->t < 0) {
        // l+v already complete, no final to move -- finalize that syllable, show new vowel
        // standalone (nothing valid to combine it with).
        r = hangul_ime_finalize(ime);
        r.finalized[r.n_finalized++] = HANGUL_VOWELS[idx];
        return r;
    }
    // l+v+t complete: the final consonant detaches to become the next syllable's lead
    // consonant, e.g. typing the vowel after "좋" re-reads it as "조" + (new syllable starting
    // with "ㅎ" + this vowel) -- standard Korean IME behavior.
    int detached_l = jongseong_to_choseong(ime->t);
    r.finalized[0] = compose(ime->l, ime->v, -1);
    r.n_finalized = 1;
    ime->l = detached_l;
    ime->v = idx;
    ime->t = -1;
    return r;
}

bool hangul_ime_backspace(hangul_ime_t *ime) {
    if (ime->t >= 0) { ime->t = -1; return true; }
    if (ime->v >= 0) { ime->v = -1; return true; }
    if (ime->l >= 0) { ime->l = -1; return true; }
    return false;
}
