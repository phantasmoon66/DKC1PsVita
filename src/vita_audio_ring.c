#include "vita_audio_ring.h"

#include <string.h>

void vita_audio_ring_init(VitaAudioRing *ring) {
    if (!ring) return;
    memset(ring->samples, 0, sizeof(ring->samples));
    atomic_store_explicit(&ring->read_pos,  0u, memory_order_relaxed);
    atomic_store_explicit(&ring->write_pos, 0u, memory_order_relaxed);
    atomic_store_explicit(&ring->underruns, 0u, memory_order_relaxed);
    atomic_store_explicit(&ring->overruns,  0u, memory_order_relaxed);
}

size_t vita_audio_ring_available_read(const VitaAudioRing *ring) {
    if (!ring) return 0;
    uint32_t w = atomic_load_explicit(&ring->write_pos, memory_order_acquire);
    uint32_t r = atomic_load_explicit(&ring->read_pos,  memory_order_acquire);
    return (size_t)(uint32_t)(w - r);
}

size_t vita_audio_ring_available_write(const VitaAudioRing *ring) {
    if (!ring) return 0;
    return (size_t)VITA_AUDIO_RING_CAPACITY - vita_audio_ring_available_read(ring);
}

size_t vita_audio_ring_write(VitaAudioRing *ring, const int16_t *stereo_src, size_t frames) {
    if (!ring || !stereo_src || frames == 0) return 0;

    uint32_t w = atomic_load_explicit(&ring->write_pos, memory_order_relaxed);
    uint32_t r = atomic_load_explicit(&ring->read_pos,  memory_order_acquire);
    size_t free_frames = (size_t)VITA_AUDIO_RING_CAPACITY - (size_t)(uint32_t)(w - r);
    if (frames > free_frames) {
        atomic_fetch_add_explicit(&ring->overruns, 1u, memory_order_relaxed);
        frames = free_frames;
    }

    for (size_t i = 0; i < frames; ++i) {
        size_t idx = (size_t)((w + (uint32_t)i) & VITA_AUDIO_RING_MASK) * 2u;
        ring->samples[idx + 0] = stereo_src[i * 2u + 0];
        ring->samples[idx + 1] = stereo_src[i * 2u + 1];
    }

    atomic_store_explicit(&ring->write_pos, w + (uint32_t)frames, memory_order_release);
    return frames;
}

size_t vita_audio_ring_read(VitaAudioRing *ring, int16_t *stereo_dst, size_t frames) {
    if (!ring || !stereo_dst || frames == 0) return 0;

    uint32_t r = atomic_load_explicit(&ring->read_pos,  memory_order_relaxed);
    uint32_t w = atomic_load_explicit(&ring->write_pos, memory_order_acquire);
    size_t avail = (size_t)(uint32_t)(w - r);
    size_t take  = (avail < frames) ? avail : frames;

    if (take < frames) {
        atomic_fetch_add_explicit(&ring->underruns, 1u, memory_order_relaxed);
    }

    for (size_t i = 0; i < take; ++i) {
        size_t idx = (size_t)((r + (uint32_t)i) & VITA_AUDIO_RING_MASK) * 2u;
        stereo_dst[i * 2u + 0] = ring->samples[idx + 0];
        stereo_dst[i * 2u + 1] = ring->samples[idx + 1];
    }
    if (take < frames) {
        memset(stereo_dst + take * 2u, 0, (frames - take) * 2u * sizeof(int16_t));
    }

    atomic_store_explicit(&ring->read_pos, r + (uint32_t)take, memory_order_release);
    return take;
}
