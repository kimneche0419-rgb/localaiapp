#include "character.h"
#include "st7789.h"
#include "pico/stdlib.h"

// Integer-only filled circle (no libm dependency -- this board's RP2040 core has no FPU, and
// every other drawing primitive in this firmware is already integer math) centered at
// (cx, cy) with radius r, one row at a time: for each row offset dy, the half-width is
// floor(sqrt(r*r - dy*dy)), found by a plain linear search from r down (r is always small here,
// at most ~16px, so this is a handful of iterations, not a hot loop worth optimizing).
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
static const uint16_t FACE_FEATURE = ST7789_RGB565(40, 30, 20);  // dark brown eyes/mouth

void character_draw(int x, int y, int size, uint16_t bg_color, face_state_t state) {
    st7789_fill_rect(x, y, size, size, bg_color); // clear this box only, not the whole bar --
                                                   // callers share the status bar with a text
                                                   // label drawn separately
    int cx = x + size / 2, cy = y + size / 2;
    int head_r = size / 2 - 1;
    fill_circle(cx, cy, head_r, FACE_SKIN);

    int eye_dx = size / 5;
    int eye_y = cy - size / 8;
    bool eyes_narrow = (state == FACE_THINKING);
    if (eyes_narrow) {
        st7789_fill_rect(cx - eye_dx - 2, eye_y, 4, 1, FACE_FEATURE);
        st7789_fill_rect(cx + eye_dx - 2, eye_y, 4, 1, FACE_FEATURE);
    } else {
        fill_circle(cx - eye_dx, eye_y, 2, FACE_FEATURE);
        fill_circle(cx + eye_dx, eye_y, 2, FACE_FEATURE);
    }

    int mouth_y = cy + size / 5;
    switch (state) {
    case FACE_THINKING:
        fill_circle(cx, mouth_y, 2, FACE_FEATURE);
        break;
    case FACE_TALKING_A: // open
        fill_circle(cx, mouth_y, 4, FACE_FEATURE);
        break;
    case FACE_TALKING_B: // closed
        st7789_fill_rect(cx - 6, mouth_y, 12, 2, FACE_FEATURE);
        break;
    case FACE_HAPPY:
        // A flat mouth plus two corners raised a couple pixels reads as a smile at this scale,
        // without needing an actual arc-drawing routine.
        st7789_fill_rect(cx - 5, mouth_y, 10, 2, FACE_FEATURE);
        st7789_fill_rect(cx - 7, mouth_y - 2, 2, 2, FACE_FEATURE);
        st7789_fill_rect(cx + 5, mouth_y - 2, 2, 2, FACE_FEATURE);
        break;
    case FACE_SAD:
        // Same trick, corners lowered instead of raised -- a frown.
        st7789_fill_rect(cx - 5, mouth_y, 10, 2, FACE_FEATURE);
        st7789_fill_rect(cx - 7, mouth_y + 2, 2, 2, FACE_FEATURE);
        st7789_fill_rect(cx + 5, mouth_y + 2, 2, 2, FACE_FEATURE);
        break;
    case FACE_IDLE:
    default:
        st7789_fill_rect(cx - 6, mouth_y, 12, 2, FACE_FEATURE);
        break;
    }
}

void character_talk_animation(int x, int y, int size, uint16_t bg_color) {
    for (int i = 0; i < 4; i++) {
        character_draw(x, y, size, bg_color, FACE_TALKING_A);
        sleep_ms(180);
        character_draw(x, y, size, bg_color, FACE_TALKING_B);
        sleep_ms(180);
    }
}
