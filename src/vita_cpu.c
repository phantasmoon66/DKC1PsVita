#include "vita_cpu.h"
#include "vita_log.h"
#include "vita_platform.h"
#include "vita_timing.h"

#include <stdatomic.h>
#include <string.h>

#ifdef __vita__
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#endif

static VitaCpuStats     g_cpu_stats;
static _Atomic uint64_t g_core_busy_us[4];
static uint64_t         g_last_report_us = 0;

#ifdef __vita__
typedef struct VitaRowWorker {
    int              core_idx;
    int              affinity_mask;
    SceUID           thid;
    SceUID           sem_start;
    SceUID           sem_done;
    VitaRowWorkerFn  fn;
    void            *user_ctx;
    uint32_t         y_start;
    uint32_t         y_end;
    bool             running;
} VitaRowWorker;

static VitaRowWorker    g_workers[2]; /* Core 1 (USER_1) & Core 2 (USER_2) */
static bool             g_workers_ready = false;
static int core3_probe_entry(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    /* Lightweight no-op probe confirming kernel permits scheduling on Core 3 */
    return 0;
}

static bool probe_capunlocker_core3(void) {
    SceUID thid = sceKernelCreateThread("dkc1_core3_probe",
                                        core3_probe_entry,
                                        0x10000100,
                                        0x4000,
                                        0,
                                        SCE_KERNEL_CPU_MASK_SYSTEM,
                                        NULL);
    if (thid < 0) {
        return false;
    }
    int start_rc = sceKernelStartThread(thid, 0, NULL);
    if (start_rc < 0) {
        sceKernelDeleteThread(thid);
        return false;
    }
    SceUInt timeout = 500000u; /* 500 ms safety timeout */
    int exit_status = 0;
    int wait_rc = sceKernelWaitThreadEnd(thid, &exit_status, &timeout);
    sceKernelDeleteThread(thid);
    return (wait_rc >= 0 && exit_status == 0);
}

static int row_worker_thread_main(SceSize args, void *argp) {
    (void)args;
    VitaRowWorker *w = *(VitaRowWorker **)argp;
    while (w->running) {
        if (sceKernelWaitSema(w->sem_start, 1, NULL) < 0) {
            break;
        }
        if (!w->running) {
            sceKernelSignalSema(w->sem_done, 1);
            break;
        }
        uint64_t t0 = vita_time_us();
        if (w->fn) {
            w->fn(w->y_start, w->y_end, w->user_ctx);
        }
        uint64_t t1 = vita_time_us();
        vita_cpu_record_busy_us(w->core_idx, (t1 >= t0) ? (t1 - t0) : 0u);
        sceKernelSignalSema(w->sem_done, 1);
    }
    return 0;
}
#endif

void vita_cpu_query_clocks(VitaClockInfo *out_clocks) {
    if (!out_clocks) return;
    memset(out_clocks, 0, sizeof(*out_clocks));
#ifdef __vita__
    /* STRICTLY READ-ONLY clock telemetry: never call scePowerSet*ClockFrequency(). */
    out_clocks->arm_mhz  = scePowerGetArmClockFrequency();
    out_clocks->gpu_mhz  = scePowerGetGpuClockFrequency();
    out_clocks->bus_mhz  = scePowerGetBusClockFrequency();
    out_clocks->xbar_mhz = scePowerGetGpuXbarClockFrequency();
    out_clocks->matches_stock_target =
        (out_clocks->arm_mhz <= VITA_STOCK_CPU_MHZ + 5) &&
        (out_clocks->gpu_mhz <= VITA_STOCK_GPU_MHZ + 5);
#else
    out_clocks->arm_mhz  = VITA_STOCK_CPU_MHZ;
    out_clocks->gpu_mhz  = VITA_STOCK_GPU_MHZ;
    out_clocks->bus_mhz  = 111;
    out_clocks->xbar_mhz = 111;
    out_clocks->matches_stock_target = true;
#endif
}

void vita_cpu_init(void) {
    memset(&g_cpu_stats, 0, sizeof(g_cpu_stats));
    for (int i = 0; i < 4; ++i) {
        atomic_store_explicit(&g_core_busy_us[i], 0ULL, memory_order_relaxed);
    }
    g_last_report_us = vita_time_us();

    vita_cpu_query_clocks(&g_cpu_stats.clocks);
    vita_log_tagged(VITA_LOG_PERF, VITA_BOTTLENECK_CPU, "stock_clock_telemetry",
                    "observed clocks (read-only, no OC): ARM=%d MHz GPU=%d MHz BUS=%d MHz XBAR=%d MHz target=%d/%d MHz",
                    g_cpu_stats.clocks.arm_mhz,
                    g_cpu_stats.clocks.gpu_mhz,
                    g_cpu_stats.clocks.bus_mhz,
                    g_cpu_stats.clocks.xbar_mhz,
                    VITA_STOCK_CPU_MHZ, VITA_STOCK_GPU_MHZ);

#ifdef __vita__
    g_cpu_stats.core3_unlocked = probe_capunlocker_core3();
    g_cpu_stats.active_core_count = g_cpu_stats.core3_unlocked ? 4 : 3;
    g_cpu_stats.audio_affinity_mask = g_cpu_stats.core3_unlocked
                                          ? SCE_KERNEL_CPU_MASK_SYSTEM
                                          : SCE_KERNEL_CPU_MASK_USER_2;

    if (g_cpu_stats.core3_unlocked) {
        vita_log_tagged(VITA_LOG_PERF, VITA_BOTTLENECK_CPU, "capunlocker_4core_active",
                        "Core 3 (SCE_KERNEL_CPU_MASK_SYSTEM) unlocked: layout Core0=Game/Present Core1=VideoA Core2=VideoB Core3=Audio/IO");
    } else {
        vita_log_tagged(VITA_LOG_WARN, VITA_BOTTLENECK_CPU, "capunlocker_absent_3core_fallback",
                        "Core 3 unavailable (CapUnlocker not installed); falling back cleanly to 3 cores: Core0=Game/Present Core1=VideoA Core2=VideoB+Audio");
    }

    const int masks[2] = { SCE_KERNEL_CPU_MASK_USER_1, SCE_KERNEL_CPU_MASK_USER_2 };
    const char *names[2] = { "dkc1_video_c1", "dkc1_video_c2" };
    g_workers_ready = true;
    for (int i = 0; i < 2; ++i) {
        memset(&g_workers[i], 0, sizeof(g_workers[i]));
        g_workers[i].core_idx      = i + 1;
        g_workers[i].affinity_mask = masks[i];
        g_workers[i].running       = true;
        g_workers[i].sem_start     = sceKernelCreateSema("dkc1_w_start", 0, 0, 1, NULL);
        g_workers[i].sem_done      = sceKernelCreateSema("dkc1_w_done",  0, 0, 1, NULL);
        g_workers[i].thid          = sceKernelCreateThread(names[i],
                                                           row_worker_thread_main,
                                                           0x10000100,
                                                           0x10000,
                                                           0,
                                                           masks[i],
                                                           NULL);
        if (g_workers[i].sem_start < 0 || g_workers[i].sem_done < 0 || g_workers[i].thid < 0) {
            g_workers_ready = false;
            vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_CPU, "worker_thread_create_failed",
                            "worker=%d failed to initialize; running scanlines synchronously on Core 0", i);
        } else {
            VitaRowWorker *ptr = &g_workers[i];
            sceKernelStartThread(g_workers[i].thid, sizeof(ptr), &ptr);
        }
    }
#else
    g_cpu_stats.core3_unlocked = true;
    g_cpu_stats.active_core_count = 4;
    g_cpu_stats.audio_affinity_mask = 0x80000;
#endif
}

void vita_cpu_shutdown(void) {
#ifdef __vita__
    for (int i = 0; i < 2; ++i) {
        if (g_workers[i].thid >= 0 && g_workers[i].running) {
            g_workers[i].running = false;
            sceKernelSignalSema(g_workers[i].sem_start, 1);
            SceUInt timeout = 500000u;
            sceKernelWaitThreadEnd(g_workers[i].thid, NULL, &timeout);
            sceKernelDeleteThread(g_workers[i].thid);
            g_workers[i].thid = -1;
        }
        if (g_workers[i].sem_start >= 0) {
            sceKernelDeleteSema(g_workers[i].sem_start);
            g_workers[i].sem_start = -1;
        }
        if (g_workers[i].sem_done >= 0) {
            sceKernelDeleteSema(g_workers[i].sem_done);
            g_workers[i].sem_done = -1;
        }
    }
    g_workers_ready = false;
#endif
}

void vita_cpu_run_parallel_rows(uint32_t total_rows, VitaRowWorkerFn fn, void *user_ctx) {
    if (!fn || total_rows == 0) return;

#ifdef __vita__
    if (g_workers_ready && total_rows >= 4u) {
        uint32_t mid = total_rows / 2u;
        g_workers[0].fn       = fn;
        g_workers[0].user_ctx = user_ctx;
        g_workers[0].y_start  = 0u;
        g_workers[0].y_end    = mid;

        g_workers[1].fn       = fn;
        g_workers[1].user_ctx = user_ctx;
        g_workers[1].y_start  = mid;
        g_workers[1].y_end    = total_rows;

        sceKernelSignalSema(g_workers[0].sem_start, 1);
        sceKernelSignalSema(g_workers[1].sem_start, 1);

        sceKernelWaitSema(g_workers[0].sem_done, 1, NULL);
        sceKernelWaitSema(g_workers[1].sem_done, 1, NULL);
        return;
    }
#endif
    uint64_t t0 = vita_time_us();
    fn(0u, total_rows, user_ctx);
    uint64_t t1 = vita_time_us();
    vita_cpu_record_busy_us(0, (t1 >= t0) ? (t1 - t0) : 0u);
}

void vita_cpu_record_busy_us(int core_index, uint64_t busy_us) {
    if (core_index < 0 || core_index >= 4) return;
    atomic_fetch_add_explicit(&g_core_busy_us[core_index], busy_us, memory_order_relaxed);
}

void vita_cpu_sample_and_maybe_report(uint64_t now_us) {
#ifdef __vita__
    SceKernelThreadRunStatus rs;
    memset(&rs, 0, sizeof(rs));
    rs.size = sizeof(rs);
    if (sceKernelGetThreadRunStatus(sceKernelGetThreadId(), &rs) >= 0) {
        for (int c = 0; c < 4; ++c) {
            if (rs.cpuInfo[c].threadId > 0) {
                g_cpu_stats.core_run_samples[c]++;
            }
        }
    }
#endif

    if (now_us <= g_last_report_us) return;
    uint64_t window_us = now_us - g_last_report_us;
    if (window_us < 1000000ULL) return; /* 1-second telemetry window */
    g_last_report_us = now_us;

    for (int c = 0; c < 4; ++c) {
        uint64_t busy = atomic_exchange_explicit(&g_core_busy_us[c], 0ULL, memory_order_relaxed);
        double pct = (100.0 * (double)busy) / (double)window_us;
        if (pct > 100.0) pct = 100.0;
        g_cpu_stats.core_load_pct[c] = pct;
    }

    vita_log_tagged(VITA_LOG_PERF, VITA_BOTTLENECK_CPU, "per_core_load_1s",
                    "cores=%d core0=%.1f%% core1=%.1f%% core2=%.1f%% core3=%.1f%% (capunlocker=%s) samples=[%u,%u,%u,%u]",
                    g_cpu_stats.active_core_count,
                    g_cpu_stats.core_load_pct[0],
                    g_cpu_stats.core_load_pct[1],
                    g_cpu_stats.core_load_pct[2],
                    g_cpu_stats.core_load_pct[3],
                    g_cpu_stats.core3_unlocked ? "yes" : "no",
                    g_cpu_stats.core_run_samples[0],
                    g_cpu_stats.core_run_samples[1],
                    g_cpu_stats.core_run_samples[2],
                    g_cpu_stats.core_run_samples[3]);
}

void vita_cpu_get_stats(VitaCpuStats *out_stats) {
    if (out_stats) *out_stats = g_cpu_stats;
}

int vita_cpu_audio_affinity_mask(void) {
    return g_cpu_stats.audio_affinity_mask;
}
