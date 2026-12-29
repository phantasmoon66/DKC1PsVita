#include "vita_bench.h"
#include "vita_log.h"
#include "vita_neon.h"
#include "vita_platform.h"
#include "vita_timing.h"

#include <stdlib.h>
#include <string.h>

static void log_kernel_result(const VitaBenchKernelResult *r, VitaBottleneckTag tag) {
    vita_log_tagged(r->bit_exact ? VITA_LOG_PERF : VITA_LOG_ERROR,
                    tag,
                    r->name,
                    "neon=%s iters=%u scalar=%.2f us neon=%.2f us speedup=%.2fx exact=%s",
                    r->neon_compiled ? "ARM_NEON" : "scalar_fallback",
                    r->iterations,
                    r->scalar_us_per_iter,
                    r->neon_us_per_iter,
                    r->speedup,
                    r->bit_exact ? "PASS" : "FAIL");
}

bool vita_bench_run_all(uint32_t iterations, VitaBenchReport *out_report) {
    if (iterations == 0) iterations = 60u;

    const size_t px_count = (size_t)DKC1_SNES_WIDTH_16_9 * (size_t)DKC1_SNES_HEIGHT; /* 342x224 = 76608 px */
    const size_t byte_count = px_count * 4u;
    const size_t snes_audio_frames = 534u; /* 1 frame @ 32040 Hz */
    const size_t vita_audio_frames = 800u; /* 1 frame @ 48000 Hz */
    const size_t audio_samples = vita_audio_frames * 2u;

    uint8_t  *src_px    = (uint8_t *)malloc(byte_count);
    uint8_t  *dst_sc    = (uint8_t *)malloc(byte_count);
    uint8_t  *dst_ne    = (uint8_t *)malloc(byte_count);
    uint16_t *src_565   = (uint16_t *)malloc(px_count * sizeof(uint16_t));
    int16_t  *aud_a     = (int16_t *)malloc(audio_samples * sizeof(int16_t));
    int16_t  *aud_b     = (int16_t *)malloc(audio_samples * sizeof(int16_t));
    int16_t  *aud_sc    = (int16_t *)malloc(audio_samples * sizeof(int16_t));
    int16_t  *aud_ne    = (int16_t *)malloc(audio_samples * sizeof(int16_t));

    if (!src_px || !dst_sc || !dst_ne || !src_565 || !aud_a || !aud_b || !aud_sc || !aud_ne) {
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_RAM, "bench_alloc_failed",
                        "failed to allocate benchmark buffers (~1.1 MiB)");
        free(src_px); free(dst_sc); free(dst_ne); free(src_565);
        free(aud_a); free(aud_b); free(aud_sc); free(aud_ne);
        return false;
    }

    /* Deterministic test patterns */
    for (size_t i = 0; i < px_count; ++i) {
        src_px[i * 4u + 0] = (uint8_t)((i * 7u) & 0xFFu);
        src_px[i * 4u + 1] = (uint8_t)((i * 13u) & 0xFFu);
        src_px[i * 4u + 2] = (uint8_t)((i * 29u) & 0xFFu);
        src_px[i * 4u + 3] = 0x00u;
        src_565[i] = (uint16_t)((i * 257u) & 0xFFFFu);
    }
    for (size_t i = 0; i < audio_samples; ++i) {
        aud_a[i] = (int16_t)(((int32_t)(i * 173u) % 60000) - 30000);
        aud_b[i] = (int16_t)(((int32_t)(i * 97u) % 40000) - 20000);
    }

    VitaBenchReport rep;
    memset(&rep, 0, sizeof(rep));
    const bool has_neon = vita_neon_available();

    /* 1. PPU brightness + BGRX opaque pack (342x224) */
    {
        uint64_t t0 = vita_time_us();
        for (uint32_t it = 0; it < iterations; ++it) {
            vita_video_ppu_brightness_bgrx_scalar(src_px, dst_sc, px_count, 12u);
        }
        uint64_t t1 = vita_time_us();
        for (uint32_t it = 0; it < iterations; ++it) {
            vita_video_ppu_brightness_bgrx_neon(src_px, dst_ne, px_count, 12u);
        }
        uint64_t t2 = vita_time_us();

        VitaBenchKernelResult *r = &rep.ppu_brightness_bgrx;
        r->name = "neon_bench_ppu_brightness_342x224";
        r->iterations = iterations;
        r->scalar_us_per_iter = (double)(t1 - t0) / (double)iterations;
        r->neon_us_per_iter   = (double)(t2 - t1) / (double)iterations;
        r->speedup = (r->neon_us_per_iter > 0.001) ? (r->scalar_us_per_iter / r->neon_us_per_iter) : 1.0;
        r->bit_exact = (memcmp(dst_sc, dst_ne, byte_count) == 0);
        r->neon_compiled = has_neon;
        log_kernel_result(r, VITA_BOTTLENECK_BANDWIDTH);
    }

    /* 2. RGBA -> BGRX swizzle (342x224) */
    {
        uint64_t t0 = vita_time_us();
        for (uint32_t it = 0; it < iterations; ++it) {
            vita_video_rgba_to_bgrx_scalar(src_px, dst_sc, px_count);
        }
        uint64_t t1 = vita_time_us();
        for (uint32_t it = 0; it < iterations; ++it) {
            vita_video_rgba_to_bgrx_neon(src_px, dst_ne, px_count);
        }
        uint64_t t2 = vita_time_us();

        VitaBenchKernelResult *r = &rep.rgba_to_bgrx;
        r->name = "neon_bench_rgba_to_bgrx_342x224";
        r->iterations = iterations;
        r->scalar_us_per_iter = (double)(t1 - t0) / (double)iterations;
        r->neon_us_per_iter   = (double)(t2 - t1) / (double)iterations;
        r->speedup = (r->neon_us_per_iter > 0.001) ? (r->scalar_us_per_iter / r->neon_us_per_iter) : 1.0;
        r->bit_exact = (memcmp(dst_sc, dst_ne, byte_count) == 0);
        r->neon_compiled = has_neon;
        log_kernel_result(r, VITA_BOTTLENECK_BANDWIDTH);
    }

    /* 3. RGB565 -> BGRX8888 (342x224) */
    {
        uint64_t t0 = vita_time_us();
        for (uint32_t it = 0; it < iterations; ++it) {
            vita_video_rgb565_to_bgrx_scalar(src_565, dst_sc, px_count);
        }
        uint64_t t1 = vita_time_us();
        for (uint32_t it = 0; it < iterations; ++it) {
            vita_video_rgb565_to_bgrx_neon(src_565, dst_ne, px_count);
        }
        uint64_t t2 = vita_time_us();

        VitaBenchKernelResult *r = &rep.rgb565_to_bgrx;
        r->name = "neon_bench_rgb565_to_bgrx_342x224";
        r->iterations = iterations;
        r->scalar_us_per_iter = (double)(t1 - t0) / (double)iterations;
        r->neon_us_per_iter   = (double)(t2 - t1) / (double)iterations;
        r->speedup = (r->neon_us_per_iter > 0.001) ? (r->scalar_us_per_iter / r->neon_us_per_iter) : 1.0;
        r->bit_exact = (memcmp(dst_sc, dst_ne, byte_count) == 0);
        r->neon_compiled = has_neon;
        log_kernel_result(r, VITA_BOTTLENECK_CPU);
    }

    /* 4. Stereo audio gain + saturating mix (800 stereo frames / 1600 samples) */
    {
        uint32_t aud_iters = iterations * 10u;
        uint64_t t0 = vita_time_us();
        for (uint32_t it = 0; it < aud_iters; ++it) {
            vita_audio_mix_gain_s16_scalar(aud_a, aud_b, aud_sc, audio_samples, 24576);
        }
        uint64_t t1 = vita_time_us();
        for (uint32_t it = 0; it < aud_iters; ++it) {
            vita_audio_mix_gain_s16_neon(aud_a, aud_b, aud_ne, audio_samples, 24576);
        }
        uint64_t t2 = vita_time_us();

        VitaBenchKernelResult *r = &rep.audio_mix_gain;
        r->name = "neon_bench_audio_mix_gain_800f";
        r->iterations = aud_iters;
        r->scalar_us_per_iter = (double)(t1 - t0) / (double)aud_iters;
        r->neon_us_per_iter   = (double)(t2 - t1) / (double)aud_iters;
        r->speedup = (r->neon_us_per_iter > 0.001) ? (r->scalar_us_per_iter / r->neon_us_per_iter) : 1.0;
        r->bit_exact = (memcmp(aud_sc, aud_ne, audio_samples * sizeof(int16_t)) == 0);
        r->neon_compiled = has_neon;
        log_kernel_result(r, VITA_BOTTLENECK_CPU);
    }

    /* 5. Stereo linear resampler 32040 Hz -> 48000 Hz (534 -> 800 frames) */
    {
        uint32_t aud_iters = iterations * 10u;
        uint64_t t0 = vita_time_us();
        for (uint32_t it = 0; it < aud_iters; ++it) {
            vita_audio_resample_linear_s16_scalar(aud_a, snes_audio_frames, aud_sc,
                                                  vita_audio_frames,
                                                  DKC1_SNES_AUDIO_RATE, VITA_AUDIO_OUT_RATE);
        }
        uint64_t t1 = vita_time_us();
        for (uint32_t it = 0; it < aud_iters; ++it) {
            vita_audio_resample_linear_s16_neon(aud_a, snes_audio_frames, aud_ne,
                                                vita_audio_frames,
                                                DKC1_SNES_AUDIO_RATE, VITA_AUDIO_OUT_RATE);
        }
        uint64_t t2 = vita_time_us();

        VitaBenchKernelResult *r = &rep.audio_resample;
        r->name = "neon_bench_audio_resample_32040_to_48000";
        r->iterations = aud_iters;
        r->scalar_us_per_iter = (double)(t1 - t0) / (double)aud_iters;
        r->neon_us_per_iter   = (double)(t2 - t1) / (double)aud_iters;
        r->speedup = (r->neon_us_per_iter > 0.001) ? (r->scalar_us_per_iter / r->neon_us_per_iter) : 1.0;
        r->bit_exact = (memcmp(aud_sc, aud_ne, audio_samples * sizeof(int16_t)) == 0);
        r->neon_compiled = has_neon;
        log_kernel_result(r, VITA_BOTTLENECK_CPU);
    }

    rep.all_passed = rep.ppu_brightness_bgrx.bit_exact &&
                     rep.rgba_to_bgrx.bit_exact &&
                     rep.rgb565_to_bgrx.bit_exact &&
                     rep.audio_mix_gain.bit_exact &&
                     rep.audio_resample.bit_exact;

    free(src_px); free(dst_sc); free(dst_ne); free(src_565);
    free(aud_a); free(aud_b); free(aud_sc); free(aud_ne);

    if (out_report) *out_report = rep;
    return rep.all_passed;
}
