#include "character.h"
#include "st7789.h"
#include "st7789_text.h"
#include "pico/stdlib.h"

// Integer-only filled circle (no libm dependency -- this board's RP2040 core has no FPU, and
// every other drawing primitive in this firmware is already integer math) centered at
// (cx, cy) with radius r, one row at a time: for each row offset dy, the half-width is
// floor(sqrt(r*r - dy*dy)), found by a plain linear search from r down (r is always small here,
// at most ~48px for the big popup, so this is a handful of iterations, not a hot loop worth
// optimizing).
static void fill_circle(int cx, int cy, int r, uint16_t color) {
    for (int dy = -r; dy <= r; dy++) {
        int rem = r * r - dy * dy;
        int dx = r;
        while (dx * dx > rem) dx--;
        st7789_fill_rect(cx - dx, cy + dy, dx * 2 + 1, 1, color);
    }
}

static const uint16_t FACE_SKIN = ST7789_RGB565(255, 210, 90);   // warm yellow head, distinct
                                                                  // from every other UI color
static const uint16_t FACE_FEATURE = ST7789_RGB565(40, 30, 20);  // dark brown eyes/mouth/brows

// Clears just the mouth's bounding box back to FACE_SKIN (the mouth sits inside the head
// circle, not over the page background, so restoring to bg_color here would cut a dark notch
// out of the head) and draws `state`'s mouth shape -- factored out of character_draw() so the
// talking animation can call only this repeatedly instead of re-wiping and redrawing the whole
// face every frame, which at the bigger popup size was visibly flickering the entire head.
static void draw_mouth(int cx, int mouth_y, int size, face_state_t state) {
    int mouth_w = size / 6 > 3 ? size / 6 : 3;
    int smile_h = size / 16 > 1 ? size / 16 : 1;
    int corner_w = size / 16 > 1 ? size / 16 : 1;
    int corner_off = size / 16 > 1 ? size / 16 : 1;

    // Bounding box big enough for every mouth variant this function can draw (the widest is a
    // HAPPY/SAD smile's corner accents; the tallest is TALKING_A's open-mouth circle) --
    // computed from the same size-relative values used below instead of a fixed guess, so it
    // stays correct at both the small status-bar size and the much bigger popup size.
    int half_w = mouth_w + corner_w + 2;
    int vert_candidate = corner_off + corner_w + smile_h;
    int half_h = (mouth_w > vert_candidate ? mouth_w : vert_candidate) + 2;
    st7789_fill_rect(cx - half_w, mouth_y - half_h, half_w * 2, half_h * 2, FACE_SKIN);

    switch (state) {
    case FACE_THINKING:
        fill_circle(cx, mouth_y, mouth_w / 2, FACE_FEATURE);
        break;
    case FACE_SURPRISED:
        fill_circle(cx, mouth_y, mouth_w / 2 + 1, FACE_FEATURE);
        break;
    case FACE_TALKING_A: // open
        fill_circle(cx, mouth_y, mouth_w, FACE_FEATURE);
        break;
    case FACE_TALKING_B: // closed
        st7789_fill_rect(cx - mouth_w, mouth_y, mouth_w * 2, smile_h, FACE_FEATURE);
        break;
    case FACE_HAPPY:
    case FACE_WINK:
        // A flat mouth plus two corners raised a couple pixels reads as a smile at this scale,
        // without needing an actual arc-drawing routine.
        st7789_fill_rect(cx - mouth_w, mouth_y, mouth_w * 2, smile_h, FACE_FEATURE);
        st7789_fill_rect(cx - mouth_w - corner_w, mouth_y - corner_off, corner_w, corner_w,
                          FACE_FEATURE);
        st7789_fill_rect(cx + mouth_w, mouth_y - corner_off, corner_w, corner_w, FACE_FEATURE);
        break;
    case FACE_SAD:
        // Same trick, corners lowered instead of raised -- a frown.
        st7789_fill_rect(cx - mouth_w, mouth_y, mouth_w * 2, smile_h, FACE_FEATURE);
        st7789_fill_rect(cx - mouth_w - corner_w, mouth_y + corner_off, corner_w, corner_w,
                          FACE_FEATURE);
        st7789_fill_rect(cx + mouth_w, mouth_y + corner_off, corner_w, corner_w, FACE_FEATURE);
        break;
    case FACE_SLEEPY:
        st7789_fill_rect(cx - mouth_w / 2, mouth_y, mouth_w, smile_h, FACE_FEATURE);
        break;
    case FACE_IDLE:
    default:
        st7789_fill_rect(cx - mouth_w, mouth_y, mouth_w * 2, smile_h, FACE_FEATURE);
        break;
    }
}

void character_draw(int x, int y, int size, uint16_t bg_color, face_state_t state) {
    st7789_fill_rect(x, y, size, size, bg_color); // clear this box only, not the whole bar --
                                                   // callers share the status bar with a text
                                                   // label drawn separately
    int cx = x + size / 2, cy = y + size / 2;
    int head_r = size / 2 - 1;
    fill_circle(cx, cy, head_r, FACE_SKIN);

    // Every feature below is sized relative to `size` (not a fixed pixel count) so the exact
    // same drawing code produces both the small status-bar icon and the much larger popup face
    // without a second copy-pasted implementation.
    int eye_dx = size / 5;
    int eye_y = cy - size / 8;
    int eye_r = size / 16 > 1 ? size / 16 : 1;
    int narrow_w = size / 8 > 2 ? size / 8 : 2;
    int narrow_h = size / 24 > 1 ? size / 24 : 1;

    bool left_narrow = (state == FACE_THINKING || state == FACE_SLEEPY);
    bool right_narrow = left_narrow || state == FACE_WINK; // wink: only the right eye closes

    if (left_narrow) {
        st7789_fill_rect(cx - eye_dx - narrow_w / 2, eye_y, narrow_w, narrow_h, FACE_FEATURE);
    } else {
        int eye_r_l = (state == FACE_SURPRISED) ? eye_r + eye_r / 2 + 1 : eye_r;
        fill_circle(cx - eye_dx, eye_y, eye_r_l, FACE_FEATURE);
    }
    if (right_narrow) {
        st7789_fill_rect(cx + eye_dx - narrow_w / 2, eye_y, narrow_w, narrow_h, FACE_FEATURE);
    } else {
        int eye_r_r = (state == FACE_SURPRISED) ? eye_r + eye_r / 2 + 1 : eye_r;
        fill_circle(cx + eye_dx, eye_y, eye_r_r, FACE_FEATURE);
    }

    if (state == FACE_SURPRISED) {
        // Small raised eyebrow dashes above each eye -- the same narrow-rect shape used for a
        // closed eye elsewhere, just repositioned, so this doesn't need a new primitive.
        int brow_y = eye_y - eye_r - size / 12;
        st7789_fill_rect(cx - eye_dx - narrow_w / 2, brow_y, narrow_w, narrow_h, FACE_FEATURE);
        st7789_fill_rect(cx + eye_dx - narrow_w / 2, brow_y, narrow_w, narrow_h, FACE_FEATURE);
    }

    draw_mouth(cx, cy + size / 5, size, state);

    if (state == FACE_SLEEPY) {
        // A little floating "z" above the head -- text glyphs are already drawn in this
        // firmware (st7789_text), so reusing that instead of hand-drawing another shape reads
        // unambiguously as "asleep" at a glance.
        int zscale = size >= 64 ? 2 : 1;
        st7789_draw_text(x + size - 10 * zscale, y - 2, "z", zscale, FACE_FEATURE, bg_color,
                          size);
    }
}

// Shared by both animation entry points below: draws the face once with a neutral closed mouth
// (head + eyes settled, nothing left to flicker), then alternates only the small mouth region
// between open/closed frames -- the previous version called character_draw() every frame, which
// wiped and repainted the *entire* face (head, eyes, everything) each time, visibly flickering
// the whole thing instead of just looking like talking.
static void talk_frames(int cx, int cy, int size, int frame_delay_ms) {
    int mouth_y = cy + size / 5;
    for (int i = 0; i < 4; i++) {
        draw_mouth(cx, mouth_y, size, FACE_TALKING_A);
        sleep_ms(frame_delay_ms);
        draw_mouth(cx, mouth_y, size, FACE_TALKING_B);
        sleep_ms(frame_delay_ms);
    }
}

void character_talk_animation(int x, int y, int size, uint16_t bg_color) {
    character_draw(x, y, size, bg_color, FACE_TALKING_B);
    talk_frames(x + size / 2, y + size / 2, size, 180);
}

void character_big_talk_popup(int cx, int cy, int size, uint16_t bg_color) {
    int x = cx - size / 2, y = cy - size / 2;
    character_draw(x, y, size, bg_color, FACE_TALKING_B);
    talk_frames(cx, cy, size, 220);
    draw_mouth(cx, cy + size / 5, size, FACE_HAPPY);
    sleep_ms(500); // let the happy face actually be seen for a moment before the caller wipes it
}
