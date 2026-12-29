#ifndef DKC1_VITA_BENCH_H
#define DKC1_VITA_BENCH_H

#include <stdbool.h>
#include <stdint.h>

typedef struct VitaBenchKernelResult {
    const char *name;
    uint32_t    iterations;
    double      scalar_us_per_iter;
    double      neon_us_per_iter;
    double      speedup;
    bool        bit_exact;
    bool        neon_compiled;
} VitaBenchKernelResult;

typedef struct VitaBenchReport {
    VitaBenchKernelResult ppu_brightness_bgrx;
    VitaBenchKernelResult rgba_to_bgrx;
    VitaBenchKernelResult rgb565_to_bgrx;
    VitaBenchKernelResult audio_mix_gain;
    VitaBenchKernelResult audio_resample;
    bool                  all_passed;
} VitaBenchReport;

/* Run automated before (scalar) vs after (NEON) benchmark across all kernels
 * on representative DKC1 widescreen (342x224) and 48 kHz audio workloads.
 * Logs every measurement with mandatory bottleneck tags. */
bool vita_bench_run_all(uint32_t iterations, VitaBenchReport *out_report);

#endif /* DKC1_VITA_BENCH_H */
