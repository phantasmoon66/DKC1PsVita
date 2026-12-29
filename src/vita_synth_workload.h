#ifndef DKC1_VITA_SYNTH_WORKLOAD_H
#define DKC1_VITA_SYNTH_WORKLOAD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ROM-less bring-up synthetic PPU + 8-voice SPC/DSP workload.
 * Exercises parallel scanline rendering, NEON brightness/packing,
 * Sharp Bilinear calibration grids, and <1 ms/frame integer DSP + FIR echo
 * without any ROM bytes or copyrighted assets. */

typedef struct VitaSynthState {
    double   elapsed_sec;
    uint32_t frame_index;
    uint8_t  brightness_0_15;
    uint32_t voice_phase[8];
    int16_t  echo_ring[256 * 2];
    uint32_t echo_pos;
} VitaSynthState;

void vita_synth_init(VitaSynthState *st);

/* Advance delta-time driven synthetic animation state. */
void vita_synth_tick(VitaSynthState *st, double dt_sec);

/* Render a scanline range [y_start, y_end) into BGRX8888 framebuffer (stride_bytes).
 * Safe to invoke concurrently from Core 1 and Core 2 on disjoint row ranges! */
void vita_synth_render_rows_bgrx(const VitaSynthState *st,
                                 uint8_t *dst_bgrx,
                                 uint32_t width, uint32_t height,
                                 uint32_t stride_bytes,
                                 uint32_t y_start, uint32_t y_end);

/* Synthesize `frames` stereo int16 samples at 32040 Hz using an 8-voice
 * integer wave + 8-tap FIR echo workload representative of SNES S-DSP cost. */
void vita_synth_generate_dsp_audio(VitaSynthState *st,
                                   int16_t *out_stereo_32040,
                                   size_t frames);

#endif /* DKC1_VITA_SYNTH_WORKLOAD_H */
