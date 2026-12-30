#ifndef DKC1_VITA_TIMING_H
#define DKC1_VITA_TIMING_H

#include <stdbool.h>
#include <stdint.h>

/* Clamped delta-time and locked 60 FPS pacing state. */
typedef struct VitaFrameClock {
    uint64_t last_frame_us;
    double   fixed_step_sec;      /* 1.0 / 60.0 */
    double   max_dt_sec;          /* clamp large hiccups (default 0.1s) */
    double   accumulator_sec;
    double   last_dt_sec;
    double   ewma_frame_ms;
    double   ewma_fps;
    uint64_t total_frames;
    uint64_t over_budget_frames;
} VitaFrameClock;

/* 5:6 PAL cadence accumulator for running 50 Hz PAL game logic at exact
 * 50.00 Hz while keeping the Vita display strictly locked to 60 Hz vblanks
 * (5 logic steps per 6 display vblanks). */
typedef struct VitaPalCadence {
    bool     enabled_50hz;
    uint32_t accum;
    uint64_t vblanks;
    uint64_t logic_steps;
} VitaPalCadence;

/* Monotonic microsecond clock (sceKernelGetProcessTimeWide on Vita, CLOCK_MONOTONIC on host). */
uint64_t vita_time_us(void);

/* Initialize frame clock with locked 60 FPS target. */
void vita_clock_init(VitaFrameClock *clk, uint64_t now_us);

/* Advance clock with current timestamp.
 * Returns number of fixed 60 Hz logic steps to execute (0..max_steps),
 * and sets *out_dt_sec to clamped real delta time for smooth animations/telemetry. */
uint32_t vita_clock_step(VitaFrameClock *clk, uint64_t now_us,
                         uint32_t max_steps, double *out_dt_sec);

/* Compute remaining microseconds to cap at 60 FPS (16667 us) if display vblank
 * is unavailable or returns early (returns 0 if frame already reached budget). */
uint32_t vita_clock_cap_sleep_us(uint64_t frame_start_us, uint64_t now_us);

/* PAL 50 Hz cadence helpers on a locked 60 Hz display. */
void vita_pal_cadence_init(VitaPalCadence *cad, bool enable_50hz_pacing);
bool vita_pal_cadence_should_step(VitaPalCadence *cad);

#endif /* DKC1_VITA_TIMING_H */
