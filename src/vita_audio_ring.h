#ifndef DKC1_VITA_AUDIO_RING_H
#define DKC1_VITA_AUDIO_RING_H

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

/* Power-of-two stereo frame capacity (~170 ms @ 48 kHz = 32 KiB buffer). */
#define VITA_AUDIO_RING_CAPACITY 8192u
#define VITA_AUDIO_RING_MASK     (VITA_AUDIO_RING_CAPACITY - 1u)

typedef struct VitaAudioRing {
    int16_t          samples[VITA_AUDIO_RING_CAPACITY * 2u];
    _Atomic uint32_t read_pos;
    _Atomic uint32_t write_pos;
    _Atomic uint32_t underruns;
    _Atomic uint32_t overruns;
} VitaAudioRing;

void   vita_audio_ring_init(VitaAudioRing *ring);
size_t vita_audio_ring_available_read(const VitaAudioRing *ring);
size_t vita_audio_ring_available_write(const VitaAudioRing *ring);

/* Producer (DSP/APU thread): writes up to `frames` stereo frames. Returns frames written. */
size_t vita_audio_ring_write(VitaAudioRing *ring, const int16_t *stereo_src, size_t frames);

/* Consumer (SceAudioOut thread): reads `frames` stereo frames, zero-filling on underrun.
 * Returns actual non-zero frames read from ring. */
size_t vita_audio_ring_read(VitaAudioRing *ring, int16_t *stereo_dst, size_t frames);

#endif /* DKC1_VITA_AUDIO_RING_H */
