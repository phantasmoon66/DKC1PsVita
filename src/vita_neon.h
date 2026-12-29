#ifndef DKC1_VITA_NEON_H
#define DKC1_VITA_NEON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Returns true when compiled with ARM NEON SIMD acceleration enabled. */
bool vita_neon_available(void);

/* 1. RGBA8888 [R,G,B,A] -> BGRX8888 [B,G,R,0xFF] swizzle & opaque pack
 *    (useful for capture/overlay conversion and non-native buffers). */
void vita_video_rgba_to_bgrx_scalar(const uint8_t *src_rgba, uint8_t *dst_bgrx, size_t pixel_count);
void vita_video_rgba_to_bgrx_neon(const uint8_t *src_rgba, uint8_t *dst_bgrx, size_t pixel_count);

/* 2. RGB565 (16-bit LE) -> BGRX8888 [B,G,R,0xFF] conversion (8 px/iter NEON). */
void vita_video_rgb565_to_bgrx_scalar(const uint16_t *src_565, uint8_t *dst_bgrx, size_t pixel_count);
void vita_video_rgb565_to_bgrx_neon(const uint16_t *src_565, uint8_t *dst_bgrx, size_t pixel_count);

/* 3. SNES PPU scanline brightness scale (0..15) + opaque alpha pack on BGRX8888
 *    rows (matches DKC1Recomp PPU [B,G,R,0x00] layout -> [B',G',R',0xFF]). */
void vita_video_ppu_brightness_bgrx_scalar(const uint8_t *src_bgrx, uint8_t *dst_bgrx,
                                           size_t pixel_count, uint8_t brightness_0_15);
void vita_video_ppu_brightness_bgrx_neon(const uint8_t *src_bgrx, uint8_t *dst_bgrx,
                                         size_t pixel_count, uint8_t brightness_0_15);

/* 4. Stereo int16_t gain + saturating mix: dst[i] = sat16(src_a[i]*gain_q15 + src_b[i]). */
void vita_audio_mix_gain_s16_scalar(const int16_t *src_a, const int16_t *src_b,
                                    int16_t *dst, size_t sample_count, int16_t gain_q15);
void vita_audio_mix_gain_s16_neon(const int16_t *src_a, const int16_t *src_b,
                                  int16_t *dst, size_t sample_count, int16_t gain_q15);

/* 5. Stereo int16_t linear resampler (32040 Hz SNES -> 48000 Hz Vita Main Audio).
 *    Returns number of stereo output frames written (up to dst_frames). */
size_t vita_audio_resample_linear_s16_scalar(const int16_t *src_stereo, size_t src_frames,
                                             int16_t *dst_stereo, size_t dst_frames,
                                             uint32_t src_rate, uint32_t dst_rate);
size_t vita_audio_resample_linear_s16_neon(const int16_t *src_stereo, size_t src_frames,
                                           int16_t *dst_stereo, size_t dst_frames,
                                           uint32_t src_rate, uint32_t dst_rate);

#endif /* DKC1_VITA_NEON_H */
