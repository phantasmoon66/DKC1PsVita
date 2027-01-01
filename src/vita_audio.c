#include "vita_audio.h"
#include "vita_cpu.h"
#include "vita_log.h"
#include "vita_neon.h"
#include "vita_platform.h"
#include "vita_timing.h"

#include <stdatomic.h>
#include <string.h>

#ifdef __vita__
#include <psp2/audioout.h>
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr.h>
#endif

static VitaAudioRing   g_audio_ring;
static VitaAudioStats  g_audio_stats;

#ifdef __vita__
static _Atomic bool    g_audio_running = false;
static SceUID g_audio_thread = -1;
/* Triple-buffered 16-bit stereo PCM output buffers for SceAudioOut */
static int16_t g_audio_out_bufs[3][VITA_AUDIO_GRAIN_SAMPLES * VITA_AUDIO_CHANNELS]
    __attribute__((aligned(64)));

static int audio_consumer_thread(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    int buf_idx = 0;
    while (atomic_load_explicit(&g_audio_running, memory_order_acquire)) {
        int16_t *buf = g_audio_out_bufs[buf_idx];
        uint64_t t0 = vita_time_us();
        (void)vita_audio_ring_read(&g_audio_ring, buf, VITA_AUDIO_GRAIN_SAMPLES);
        uint64_t t1 = vita_time_us();
        vita_cpu_record_busy_us(g_audio_stats.thread_core_index, (t1 >= t0) ? (t1 - t0) : 0u);

        if (g_audio_stats.port_id >= 0) {
            (void)sceAudioOutOutput(g_audio_stats.port_id, buf);
        } else {
            sceKernelDelayThread(10000);
        }
        buf_idx = (buf_idx + 1) % 3;
    }
    return 0;
}
#endif

bool vita_audio_init(void) {
    memset(&g_audio_stats, 0, sizeof(g_audio_stats));
    g_audio_stats.port_id        = -1;
    g_audio_stats.sample_rate_hz = VITA_AUDIO_OUT_RATE;
    g_audio_stats.grain_samples  = VITA_AUDIO_GRAIN_SAMPLES;
    vita_audio_ring_init(&g_audio_ring);

    VitaCpuStats cpu;
    vita_cpu_get_stats(&cpu);
    g_audio_stats.thread_core_index = cpu.core3_unlocked ? 3 : 2;

#ifdef __vita__
    int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN,
                                   (int)VITA_AUDIO_GRAIN_SAMPLES,
                                   (int)VITA_AUDIO_OUT_RATE,
                                   SCE_AUDIO_OUT_MODE_STEREO);
    if (port < 0) {
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_CPU, "audio_open_port_failed",
                        "sceAudioOutOpenPort(48000Hz, len=%u) returned 0x%08X",
                        VITA_AUDIO_GRAIN_SAMPLES, (unsigned)port);
        return false;
    }
    g_audio_stats.port_id = port;
    int vol[2] = { SCE_AUDIO_VOLUME_0DB, SCE_AUDIO_VOLUME_0DB };
    (void)sceAudioOutSetVolume(port, SCE_AUDIO_VOLUME_FLAG_L_CH | SCE_AUDIO_VOLUME_FLAG_R_CH, vol);

    atomic_store_explicit(&g_audio_running, true, memory_order_release);
    int mask = vita_cpu_audio_affinity_mask();
    /* High priority (0x40) prevents audio glitching under frame spikes */
    g_audio_thread = sceKernelCreateThread("dkc1_audio_out",
                                           audio_consumer_thread,
                                           0x40,
                                           0x10000,
                                           0,
                                           mask,
                                           NULL);
    if (g_audio_thread < 0) {
        atomic_store_explicit(&g_audio_running, false, memory_order_release);
        sceAudioOutReleasePort(port);
        g_audio_stats.port_id = -1;
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_CPU, "audio_thread_create_failed",
                        "sceKernelCreateThread(mask=0x%X) returned 0x%08X",
                        (unsigned)mask, (unsigned)g_audio_thread);
        return false;
    }
    sceKernelStartThread(g_audio_thread, 0, NULL);
    g_audio_stats.initialized = true;

    vita_log_tagged(VITA_LOG_PERF, VITA_BOTTLENECK_CPU, "audio_subsystem_ready",
                    "SceAudioOut MAIN port=%d rate=%u Hz grain=%u core=%d budget=<1000 us/frame",
                    port, VITA_AUDIO_OUT_RATE, VITA_AUDIO_GRAIN_SAMPLES,
                    g_audio_stats.thread_core_index);
    return true;
#else
    g_audio_stats.initialized = true;
    return true;
#endif
}

void vita_audio_shutdown(void) {
#ifdef __vita__
    if (atomic_exchange_explicit(&g_audio_running, false, memory_order_acq_rel)) {
        if (g_audio_thread >= 0) {
            SceUInt timeout = 500000u;
            sceKernelWaitThreadEnd(g_audio_thread, NULL, &timeout);
            sceKernelDeleteThread(g_audio_thread);
            g_audio_thread = -1;
        }
    }
    if (g_audio_stats.port_id >= 0) {
        sceAudioOutReleasePort(g_audio_stats.port_id);
        g_audio_stats.port_id = -1;
    }
#endif
    g_audio_stats.initialized = false;
}

bool vita_audio_check_budget_us(double total_audio_us) {
    return total_audio_us < (double)VITA_AUDIO_BUDGET_US;
}

void vita_audio_submit_snes_frame(const int16_t *pcm_stereo, size_t src_frames,
                                  uint32_t src_rate_hz, uint64_t producer_dsp_us) {
    if (!pcm_stereo || src_frames == 0) return;

    static int16_t resampled[1024 * 2];
    static int16_t zeros[1024 * 2];
    static int16_t mixed[1024 * 2];

    uint64_t t0 = vita_time_us();
    size_t dst_frames = src_frames;
    const int16_t *to_push = pcm_stereo;

    if (src_rate_hz != VITA_AUDIO_OUT_RATE && src_rate_hz > 0) {
        dst_frames = (size_t)(((uint64_t)src_frames * VITA_AUDIO_OUT_RATE + src_rate_hz / 2u) / src_rate_hz);
        if (dst_frames > 1024u) dst_frames = 1024u;
        vita_audio_resample_linear_s16_neon(pcm_stereo, src_frames,
                                            resampled, dst_frames,
                                            src_rate_hz, VITA_AUDIO_OUT_RATE);
        /* Apply NEON saturating master gain staging (0.95 Q15 = 31129) */
        memset(zeros, 0, dst_frames * 2u * sizeof(int16_t));
        vita_audio_mix_gain_s16_neon(resampled, zeros, mixed, dst_frames * 2u, 31129);
        to_push = mixed;
    }

    (void)vita_audio_ring_write(&g_audio_ring, to_push, dst_frames);
    uint64_t t1 = vita_time_us();

    uint64_t convert_us = (t1 >= t0) ? (t1 - t0) : 0u;
    double total_us = (double)(producer_dsp_us + convert_us);

    vita_cpu_record_busy_us(g_audio_stats.thread_core_index, producer_dsp_us + convert_us);

    g_audio_stats.last_frame_cost_us = total_us;
    if (g_audio_stats.frames_submitted == 0) {
        g_audio_stats.avg_frame_cost_us = total_us;
    } else {
        g_audio_stats.avg_frame_cost_us = g_audio_stats.avg_frame_cost_us * 0.95 + total_us * 0.05;
    }
    if (total_us > g_audio_stats.peak_frame_cost_us) {
        g_audio_stats.peak_frame_cost_us = total_us;
    }
    g_audio_stats.frames_submitted++;

    if (!vita_audio_check_budget_us(total_us)) {
        g_audio_stats.budget_exceeded_count++;
        vita_log_tagged(VITA_LOG_WARN, VITA_BOTTLENECK_CPU, "audio_frame_budget_exceeded",
                        "audio_us=%.1f us (dsp=%llu + neon_resample=%llu) exceeded 1000 us (<1 ms) budget",
                        total_us,
                        (unsigned long long)producer_dsp_us,
                        (unsigned long long)convert_us);
    }
}

void vita_audio_get_stats(VitaAudioStats *out_stats) {
    if (!out_stats) return;
    g_audio_stats.ring_underruns = atomic_load_explicit(&g_audio_ring.underruns, memory_order_relaxed);
    g_audio_stats.ring_overruns  = atomic_load_explicit(&g_audio_ring.overruns,  memory_order_relaxed);
    *out_stats = g_audio_stats;
}
