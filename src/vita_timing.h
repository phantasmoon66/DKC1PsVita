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

#endif /* DKC1_VITA_TIMING_H */
