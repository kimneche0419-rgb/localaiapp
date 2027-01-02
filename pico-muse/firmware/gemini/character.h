// A tiny pixel-art mascot face shown in the status bar, next to the text status label --
// reacting to what the board is doing (idle, thinking about a reply, talking through one,
// happy about a reply, or sad about an error), the way Meta's Muse Charm shows an animated
// character rather than a bare text log. Built from only st7789_fill_rect + a small filled-
// circle helper (no sprite/bitmap assets, no extra flash budget) since every face here is just
// a handful of circles and rectangles -- recognizable, not a faithful character illustration.
#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef enum {
    FACE_IDLE,      // neutral resting face -- shown at boot and after "Clear chat"
    FACE_THINKING,  // half-closed eyes, small "o" mouth -- shown while waiting on Gemini
    FACE_TALKING_A, // mouth open -- one frame of the talking animation
    FACE_TALKING_B, // mouth closed -- the other frame
    FACE_HAPPY,     // smiling -- shown after a successful reply
    FACE_SAD,       // frowning -- shown after an error (API failure, no WiFi, ...)
} face_state_t;

// Draws the mascot in a `size`x`size` box with its top-left corner at (x, y), against
// `bg_color` (must match whatever's already filled there -- this blits directly, no clear of
// its own, so it composites cleanly into set_status()'s already-colored status bar).
void character_draw(int x, int y, int size, uint16_t bg_color, face_state_t state);

// Blocking: alternates FACE_TALKING_A/FACE_TALKING_B a few times (roughly timed to how long a
// short reply takes to read, not lip-synced to real phonemes -- this board has no audio
// hardware, so there is nothing to actually sync to) before the caller settles on a final
// resting face of its own choosing.
void character_talk_animation(int x, int y, int size, uint16_t bg_color);
