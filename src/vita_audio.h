#ifndef DKC1_VITA_AUDIO_H
#define DKC1_VITA_AUDIO_H

#include "vita_audio_ring.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct VitaAudioStats {
    bool     initialized;
    int      port_id;
    int      thread_core_index; /* 3 when CapUnlocker active, else 2 */
    uint32_t sample_rate_hz;
    uint32_t grain_samples;
    double   last_frame_cost_us;
    double   avg_frame_cost_us;
    double   peak_frame_cost_us;
    uint64_t frames_submitted;
    uint64_t budget_exceeded_count; /* count of frames exceeding 1000 us (< 1 ms budget) */
    uint32_t ring_underruns;
    uint32_t ring_overruns;
} VitaAudioStats;

/* Initialize SceAudioOut MAIN port at 48000 Hz stereo + lock-free SPSC consumer thread
 * pinned to Core 3 (CapUnlocker) or Core 2 (3-core fallback). */
bool vita_audio_init(void);
void vita_audio_shutdown(void);

/* Resample one frame of SNES 32040 Hz stereo audio -> 48000 Hz using ARM NEON
 * (or push direct 48000 Hz PCM) into the lock-free SPSC ring, measuring total
 * audio work duration against the strict < 1 ms (1000 us) per-frame budget. */
void vita_audio_submit_snes_frame(const int16_t *pcm_stereo, size_t src_frames,
                                  uint32_t src_rate_hz, uint64_t producer_dsp_us);

/* Host-testable helper: validates audio frame duration against VITA_AUDIO_BUDGET_US. */
bool vita_audio_check_budget_us(double total_audio_us);

void vita_audio_get_stats(VitaAudioStats *out_stats);

#endif /* DKC1_VITA_AUDIO_H */
