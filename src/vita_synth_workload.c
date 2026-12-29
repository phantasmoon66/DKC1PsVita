#include "vita_synth_workload.h"
#include "vita_neon.h"

#include <string.h>

/* 8-tap symmetric integer FIR echo coefficients (SNES S-DSP style, sum <= 128) */
static const int16_t kFirTaps[8] = { 12, 24, 32, 24, 12, 6, 4, 2 };

/* 8 voice phase increments (Q16.16) for a mellow jungle-inspired pentatonic chord */
static const uint32_t kVoiceStep[8] = {
    17480u, 22024u, 26190u, 34960u,
    44048u, 52380u, 65995u, 8740u
};

void vita_synth_init(VitaSynthState *st) {
    if (!st) return;
    memset(st, 0, sizeof(*st));
    st->brightness_0_15 = 15u;
}

void vita_synth_tick(VitaSynthState *st, double dt_sec) {
    if (!st) return;
    if (dt_sec < 0.0) dt_sec = 0.0;
    if (dt_sec > 0.1) dt_sec = 0.1;
    st->elapsed_sec += dt_sec;
    st->frame_index++;
}

void vita_synth_render_rows_bgrx(const VitaSynthState *st,
                                 uint8_t *dst_bgrx,
                                 uint32_t width, uint32_t height,
                                 uint32_t stride_bytes,
                                 uint32_t y_start, uint32_t y_end) {
    if (!st || !dst_bgrx || width == 0 || height == 0) return;
    if (y_end > height) y_end = height;
    if (y_start >= y_end) return;

    /* Delta-time driven scroll offsets (pixels/sec, completely frame-rate independent) */
    const uint32_t scroll_bg1 = (uint32_t)(st->elapsed_sec * 60.0);
    const uint32_t scroll_bg2 = (uint32_t)(st->elapsed_sec * 28.0);
    const uint32_t bar_x      = (uint32_t)(st->elapsed_sec * 120.0) % width;

    uint8_t row_scratch[448 * 4];
    const uint32_t safe_w = (width <= 448u) ? width : 448u;

    for (uint32_t y = y_start; y < y_end; ++y) {
        uint8_t *row_out = dst_bgrx + (size_t)y * stride_bytes;

        for (uint32_t x = 0; x < safe_w; ++x) {
            uint8_t r, g, b;

            if (y < 24u) {
                /* Top calibration strip: 1px checkerboard for Sharp Bilinear verification */
                uint8_t chk = (uint8_t)(((x ^ y) & 1u) ? 232u : 28u);
                r = chk; g = chk; b = chk;
            } else if (y >= height - 24u) {
                /* Bottom RGB gradient ramp for color precision verification */
                uint8_t ramp = (uint8_t)((x * 255u) / (safe_w > 1u ? (safe_w - 1u) : 1u));
                uint32_t band = (y - (height - 24u)) / 8u;
                r = (band == 0u) ? ramp : 16u;
                g = (band == 1u) ? ramp : 16u;
                b = (band == 2u) ? ramp : 16u;
            } else {
                /* Dual-layer parallax geometric canopy pattern (zero copyrighted art) */
                uint32_t sx1 = x + scroll_bg1;
                uint32_t sx2 = x + scroll_bg2;
                uint32_t tile1 = ((sx1 >> 4) + (y >> 4)) & 3u;
                uint32_t tile2 = ((sx2 >> 5) + (y >> 5)) & 1u;

                r = (uint8_t)(18u + tile1 * 14u + tile2 * 10u);
                g = (uint8_t)(48u + tile1 * 24u + ((y * 80u) / height));
                b = (uint8_t)(24u + tile2 * 22u + ((x * 40u) / safe_w));

                /* Highlight widescreen extra margins (left/right 43px in 342x224 mode) */
                if (safe_w > 256u && (x < 43u || x >= safe_w - 43u)) {
                    r = (uint8_t)(r + 24u);
                    b = (uint8_t)(b + 36u);
                }

                /* Moving vertical motion-test bar (for 60 FPS pacing & GIF capture verification) */
                uint32_t dx = (x >= bar_x) ? (x - bar_x) : (bar_x - x);
                if (dx < 6u) {
                    r = 248u; g = 204u; b = 48u;
                }
            }

            /* PPU BGRX byte layout: [B, G, R, 0x00] */
            row_scratch[x * 4u + 0] = b;
            row_scratch[x * 4u + 1] = g;
            row_scratch[x * 4u + 2] = r;
            row_scratch[x * 4u + 3] = 0x00u;
        }

        /* Apply NEON-accelerated brightness & opaque alpha pack directly into target row */
        vita_video_ppu_brightness_bgrx_neon(row_scratch, row_out, safe_w, st->brightness_0_15);
    }
}

void vita_synth_generate_dsp_audio(VitaSynthState *st,
                                   int16_t *out_stereo_32040,
                                   size_t frames) {
    if (!st || !out_stereo_32040 || frames == 0) return;

    for (size_t i = 0; i < frames; ++i) {
        int32_t mix_l = 0;
        int32_t mix_r = 0;

        /* 8 integer voices (triangle + soft pulse waves, pan spread L/R) */
        for (int v = 0; v < 8; ++v) {
            st->voice_phase[v] += kVoiceStep[v];
            uint16_t ph = (uint16_t)(st->voice_phase[v] >> 16);
            int32_t tri = (ph < 32768u) ? ((int32_t)ph - 16384) : (49152 - (int32_t)ph);
            int32_t sample = tri >> 4; /* quiet, clean headroom */
            int32_t pan_l = 8 - v;
            int32_t pan_r = 1 + v;
            mix_l += (sample * pan_l) >> 3;
            mix_r += (sample * pan_r) >> 3;
        }

        /* 8-tap integer FIR echo buffer (matches SNES S-DSP echo workload) */
        int32_t fir_l = 0;
        int32_t fir_r = 0;
        for (int t = 0; t < 8; ++t) {
            uint32_t idx = (st->echo_pos - (uint32_t)(t * 16 + 1)) & 255u;
            fir_l += (int32_t)st->echo_ring[idx * 2u + 0] * kFirTaps[t];
            fir_r += (int32_t)st->echo_ring[idx * 2u + 1] * kFirTaps[t];
        }
        fir_l >>= 9;
        fir_r >>= 9;

        int32_t out_l = mix_l + fir_l;
        int32_t out_r = mix_r + fir_r;
        if (out_l > 32767) out_l = 32767;
        if (out_l < -32768) out_l = -32768;
        if (out_r > 32767) out_r = 32767;
        if (out_r < -32768) out_r = -32768;

        st->echo_ring[st->echo_pos * 2u + 0] = (int16_t)out_l;
        st->echo_ring[st->echo_pos * 2u + 1] = (int16_t)out_r;
        st->echo_pos = (st->echo_pos + 1u) & 255u;

        out_stereo_32040[i * 2u + 0] = (int16_t)out_l;
        out_stereo_32040[i * 2u + 1] = (int16_t)out_r;
    }
}
