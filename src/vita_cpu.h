#ifndef DKC1_VITA_CPU_H
#define DKC1_VITA_CPU_H

#include <stdbool.h>
#include <stdint.h>

typedef void (*VitaRowWorkerFn)(uint32_t y_start, uint32_t y_end, void *user_ctx);

typedef struct VitaClockInfo {
    int arm_mhz;
    int gpu_mhz;
    int bus_mhz;
    int xbar_mhz;
    bool matches_stock_target; /* true when <= stock 333/166 MHz */
} VitaClockInfo;

typedef struct VitaCpuStats {
    bool     core3_unlocked;       /* true if CapUnlocker granted SCE_KERNEL_CPU_MASK_SYSTEM */
    int      active_core_count;    /* 4 with CapUnlocker, 3 on stock retail */
    int      audio_affinity_mask;  /* SYSTEM (core 3) if unlocked, else USER_2 */
    double   core_load_pct[4];     /* per-core load % over last reporting window */
    uint32_t core_run_samples[4];  /* sceKernelGetThreadRunStatus active counts */
    VitaClockInfo clocks;
} VitaCpuStats;

/* Probe clocks (READ-ONLY — never forces overclock!), probe CapUnlocker core 3,
 * and spawn persistent low-overhead scanline worker threads on Core 1 & Core 2. */
void vita_cpu_init(void);
void vita_cpu_shutdown(void);

/* Query current hardware clocks without modifying them. */
void vita_cpu_query_clocks(VitaClockInfo *out_clocks);

/* Dispatch a parallel video scanline job across Core 1 and Core 2
 * (splitting [0, total_rows) cleanly with zero per-frame thread creation). */
void vita_cpu_run_parallel_rows(uint32_t total_rows, VitaRowWorkerFn fn, void *user_ctx);

/* Accumulate busy microseconds for Core 0 (main/game) or Core 3 (audio/IO). */
void vita_cpu_record_busy_us(int core_index, uint64_t busy_us);

/* Sample sceKernelGetThreadRunStatus and flush 1-second per-core load report. */
void vita_cpu_sample_and_maybe_report(uint64_t now_us);

void vita_cpu_get_stats(VitaCpuStats *out_stats);
int  vita_cpu_audio_affinity_mask(void);

#endif /* DKC1_VITA_CPU_H */
