// A pixel-art mascot face shown in the status bar, next to the text status label -- reacting to
// what the board is doing (idle, surprised by a new message, thinking about a reply, talking
// through one, happy/winking about a reply, sad about an error, sleepy if left alone), the way
// Meta's Muse Charm shows an animated character rather than a bare text log. Built from only
// st7789_fill_rect + a small filled-circle helper (no sprite/bitmap assets, no extra flash
// budget) since every face here is just a handful of circles and rectangles -- recognizable,
// not a faithful character illustration.
#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef enum {
    FACE_IDLE,       // neutral resting face -- shown at boot and after "Clear chat"
    FACE_SURPRISED,  // wide eyes, raised brows, round mouth -- a quick reaction to K2 (send)
    FACE_THINKING,   // half-closed eyes, small "o" mouth -- shown while waiting on Gemini
    FACE_TALKING_A,  // mouth open -- one frame of the talking animation
    FACE_TALKING_B,  // mouth closed -- the other frame
    FACE_HAPPY,      // smiling -- shown after a successful reply
    FACE_WINK,       // one eye closed, smiling -- alternate happy reaction, for variety
    FACE_SAD,        // frowning -- shown after an error (API failure, no WiFi, ...)
    FACE_SLEEPY,     // closed eyes + a small "z" -- shown after being left alone a while
} face_state_t;

// Draws the mascot in a `size`x`size` box with its top-left corner at (x, y), against
// `bg_color` (must match whatever's already filled there -- this blits directly, no clear of
// its own, so it composites cleanly into set_status()'s already-colored status bar, or any
// other already-painted background).
void character_draw(int x, int y, int size, uint16_t bg_color, face_state_t state);

// Blocking: alternates FACE_TALKING_A/FACE_TALKING_B a few times in the small status-bar-sized
// box (roughly timed to how long a short reply takes to read, not lip-synced to real phonemes --
// this board has no audio hardware, so there is nothing to actually sync to).
void character_talk_animation(int x, int y, int size, uint16_t bg_color);

// The "character pops up and talks" moment: draws a much larger face (centered at `cx`, `cy`,
// `size` px square -- meant to be noticeably bigger than the status-bar icon, e.g. 2-3x) over
// whatever's currently on screen there, runs the same talking animation at that size, then
// leaves it sitting on FACE_HAPPY. Callers must redraw whatever was underneath afterward (this
// never restores a background on its own) -- it's a temporary overlay, not a permanent new UI
// element.
void character_big_talk_popup(int cx, int cy, int size, uint16_t bg_color);
