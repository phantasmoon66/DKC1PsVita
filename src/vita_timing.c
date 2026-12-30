#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include "vita_timing.h"
#include "vita_platform.h"

#ifdef __vita__
#include <psp2/kernel/processmgr.h>
#else
#include <time.h>
#endif

uint64_t vita_time_us(void) {
#ifdef __vita__
    return (uint64_t)sceKernelGetProcessTimeWide();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000L);
#endif
}

void vita_clock_init(VitaFrameClock *clk, uint64_t now_us) {
    if (!clk) return;
    clk->last_frame_us      = now_us;
    clk->fixed_step_sec     = 1.0 / VITA_TARGET_FPS;
    clk->max_dt_sec         = 0.1; /* 100 ms clamp prevents spiral of death */
    clk->accumulator_sec    = 0.0;
    clk->last_dt_sec        = clk->fixed_step_sec;
    clk->ewma_frame_ms      = 1000.0 / VITA_TARGET_FPS;
    clk->ewma_fps           = VITA_TARGET_FPS;
    clk->total_frames       = 0;
    clk->over_budget_frames = 0;
}

uint32_t vita_clock_step(VitaFrameClock *clk, uint64_t now_us,
                         uint32_t max_steps, double *out_dt_sec) {
    if (!clk) {
        if (out_dt_sec) *out_dt_sec = 1.0 / VITA_TARGET_FPS;
        return 1;
    }

    uint64_t delta_us = (now_us >= clk->last_frame_us) ? (now_us - clk->last_frame_us) : 0;
    clk->last_frame_us = now_us;

    double dt = (double)delta_us / 1000000.0;
    if (dt < 0.0) dt = 0.0;
    if (dt > clk->max_dt_sec) dt = clk->max_dt_sec;

    clk->last_dt_sec = dt;
    if (out_dt_sec) *out_dt_sec = dt;

    /* Negligible-overhead EWMA frame time & FPS smoothing */
    double frame_ms = (double)delta_us / 1000.0;
    if (frame_ms > 0.0 && frame_ms < 250.0) {
        clk->ewma_frame_ms = clk->ewma_frame_ms * 0.90 + frame_ms * 0.10;
        clk->ewma_fps      = (clk->ewma_frame_ms > 0.01) ? (1000.0 / clk->ewma_frame_ms) : VITA_TARGET_FPS;
    }

    clk->total_frames++;
    if (delta_us > VITA_FRAME_BUDGET_US + 1500u) {
        clk->over_budget_frames++;
    }

    /* Fixed 60 Hz logic accumulator with 59.94 Hz Vita vblank snap tolerance:
     * When vblank ticks at ~16.683 ms (59.94 Hz), we advance exactly 1 SNES
     * frame per vblank without jitter or double-stepping. */
    if (delta_us >= 15000u && delta_us <= 18500u && clk->accumulator_sec < clk->fixed_step_sec) {
        clk->accumulator_sec = 0.0;
        return 1u;
    }

    clk->accumulator_sec += dt;
    uint32_t steps = 0;
    if (max_steps == 0) max_steps = 1;
    while (clk->accumulator_sec >= clk->fixed_step_sec && steps < max_steps) {
        clk->accumulator_sec -= clk->fixed_step_sec;
        steps++;
    }
    /* Cap residual accumulator to prevent backlog drift */
    if (clk->accumulator_sec > clk->fixed_step_sec * 2.0) {
        clk->accumulator_sec = clk->fixed_step_sec;
    }
    return steps;
}

uint32_t vita_clock_cap_sleep_us(uint64_t frame_start_us, uint64_t now_us) {
    if (now_us <= frame_start_us) {
        return VITA_FRAME_BUDGET_US;
    }
    uint64_t elapsed = now_us - frame_start_us;
    if (elapsed >= VITA_FRAME_BUDGET_US) {
        return 0u;
    }
    return (uint32_t)(VITA_FRAME_BUDGET_US - elapsed);
}

void vita_pal_cadence_init(VitaPalCadence *cad, bool enable_50hz_pacing) {
    if (!cad) return;
    cad->enabled_50hz = enable_50hz_pacing;
    cad->accum        = 0u;
    cad->vblanks      = 0u;
    cad->logic_steps  = 0u;
}

bool vita_pal_cadence_should_step(VitaPalCadence *cad) {
    if (!cad) return true;
    cad->vblanks++;
    if (!cad->enabled_50hz) {
        cad->logic_steps++;
        return true;
    }
    /* Bresenham 5:6 accumulator: 5 PAL game steps per 6 locked 60 Hz vblanks = 50.00 Hz */
    cad->accum += 5u;
    if (cad->accum >= 6u) {
        cad->accum -= 6u;
        cad->logic_steps++;
        return true;
    }
    return false;
}
