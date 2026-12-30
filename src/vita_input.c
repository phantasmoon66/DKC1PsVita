#include "vita_input.h"

#include <string.h>

#ifdef __vita__
#include <psp2/ctrl.h>
#include <psp2/touch.h>
#endif

static uint32_t g_prev_buttons = 0;

void vita_input_init(void) {
    g_prev_buttons = 0;
#ifdef __vita__
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE);
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
#endif
}

void vita_input_poll(VitaInputState *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));

#ifdef __vita__
    SceCtrlData pad;
    memset(&pad, 0, sizeof(pad));
    if (sceCtrlPeekBufferPositive(0, &pad, 1) < 0) {
        return;
    }

    const uint32_t cur     = pad.buttons;
    const uint32_t pressed = cur & (~g_prev_buttons);
    g_prev_buttons = cur;

    uint16_t m = 0;
    /* Ergonomic DKC1Vita mapping (matches SNES diamond on PS Vita face buttons):
     * Cross=B (Jump), Square=Y (Run/Roll), Circle=A (Tag), Triangle=X, L/R=L/R */
    if (cur & SCE_CTRL_CROSS)    m |= SNES_BTN_B;
    if (cur & SCE_CTRL_SQUARE)   m |= SNES_BTN_Y;
    if (cur & SCE_CTRL_CIRCLE)   m |= SNES_BTN_A;
    if (cur & SCE_CTRL_TRIANGLE) m |= SNES_BTN_X;
    if (cur & SCE_CTRL_LTRIGGER) m |= SNES_BTN_L;
    if (cur & SCE_CTRL_RTRIGGER) m |= SNES_BTN_R;
    if (cur & SCE_CTRL_START)    m |= SNES_BTN_START;
    if (cur & SCE_CTRL_SELECT)   m |= SNES_BTN_SELECT;
    if (cur & SCE_CTRL_UP)       m |= SNES_BTN_UP;
    if (cur & SCE_CTRL_DOWN)     m |= SNES_BTN_DOWN;
    if (cur & SCE_CTRL_LEFT)     m |= SNES_BTN_LEFT;
    if (cur & SCE_CTRL_RIGHT)    m |= SNES_BTN_RIGHT;

    /* Left analog stick deadzone -> D-Pad directions */
    if (pad.lx < 64)  m |= SNES_BTN_LEFT;
    if (pad.lx > 192) m |= SNES_BTN_RIGHT;
    if (pad.ly < 64)  m |= SNES_BTN_UP;
    if (pad.ly > 192) m |= SNES_BTN_DOWN;

    out->snes_mask = m;

    if (cur & SCE_CTRL_SELECT) {
        if (pressed & SCE_CTRL_TRIANGLE) out->toggle_aspect_pressed     = true;
        if (pressed & SCE_CTRL_SQUARE)   out->cycle_scaling_pressed     = true;
        if (pressed & SCE_CTRL_LTRIGGER) out->capture_png_pressed       = true;
        if (pressed & SCE_CTRL_RTRIGGER) out->capture_raw_pressed       = true;
        if (pressed & SCE_CTRL_DOWN)     out->toggle_gif_pressed        = true;
        if (pressed & SCE_CTRL_UP)       out->run_bench_pressed         = true;
        if (pressed & SCE_CTRL_RIGHT)    out->toggle_pal_pacing_pressed = true;
    }

    if ((cur & SCE_CTRL_START) && (cur & SCE_CTRL_SELECT) &&
        (cur & SCE_CTRL_LTRIGGER) && (cur & SCE_CTRL_RTRIGGER)) {
        out->quit_requested = true;
    }
#endif
}
