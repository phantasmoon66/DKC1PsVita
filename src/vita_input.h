#ifndef DKC1_VITA_INPUT_H
#define DKC1_VITA_INPUT_H

#include <stdbool.h>
#include <stdint.h>

/* SNES standard joypad bitmask matching snesrecomp RtlRunFrame(input_mask):
 * Bit 0=B, 1=Y, 2=Select, 3=Start, 4=Up, 5=Down, 6=Left, 7=Right,
 *     8=A, 9=X, 10=L, 11=R */
enum {
    SNES_BTN_B      = (1u << 0),
    SNES_BTN_Y      = (1u << 1),
    SNES_BTN_SELECT = (1u << 2),
    SNES_BTN_START  = (1u << 3),
    SNES_BTN_UP     = (1u << 4),
    SNES_BTN_DOWN   = (1u << 5),
    SNES_BTN_LEFT   = (1u << 6),
    SNES_BTN_RIGHT  = (1u << 7),
    SNES_BTN_A      = (1u << 8),
    SNES_BTN_X      = (1u << 9),
    SNES_BTN_L      = (1u << 10),
    SNES_BTN_R      = (1u << 11)
};

typedef struct VitaInputState {
    uint16_t snes_mask;
    bool     toggle_aspect_pressed;     /* Select + Triangle: toggle 16:9 (342x224) / 4:3 (256x224) */
    bool     cycle_scaling_pressed;     /* Select + Square: cycle Sharp Bilinear / Linear / Nearest */
    bool     capture_png_pressed;       /* Select + L: save static PNG capture */
    bool     capture_raw_pressed;       /* Select + R: save static RAW capture */
    bool     toggle_gif_pressed;        /* Select + Down: start/stop animated GIF + burst capture */
    bool     run_bench_pressed;         /* Select + Up: run live NEON vs scalar benchmark */
    bool     toggle_pal_pacing_pressed; /* Select + Right: toggle 50Hz (5:6 PAL) / 60Hz (1:1) */
    bool     quit_requested;            /* Start + Select + L + R: clean exit */
} VitaInputState;

void vita_input_init(void);
void vita_input_poll(VitaInputState *out);

#endif /* DKC1_VITA_INPUT_H */
