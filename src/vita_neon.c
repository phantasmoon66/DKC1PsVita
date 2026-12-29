#include "vita_neon.h"

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#define VITA_HAS_NEON 1
#else
#define VITA_HAS_NEON 0
#endif

bool vita_neon_available(void) {
    return VITA_HAS_NEON != 0;
}

/* ============================================================================
 * 1. RGBA8888 -> BGRX8888 swizzle + opaque alpha pack
 * ============================================================================ */

void vita_video_rgba_to_bgrx_scalar(const uint8_t *src_rgba, uint8_t *dst_bgrx, size_t pixel_count) {
    for (size_t i = 0; i < pixel_count; ++i) {
        const size_t off = i * 4u;
        dst_bgrx[off + 0] = src_rgba[off + 2]; /* B */
        dst_bgrx[off + 1] = src_rgba[off + 1]; /* G */
        dst_bgrx[off + 2] = src_rgba[off + 0]; /* R */
        dst_bgrx[off + 3] = 0xFFu;             /* X/A = 255 */
    }
}

void vita_video_rgba_to_bgrx_neon(const uint8_t *src_rgba, uint8_t *dst_bgrx, size_t pixel_count) {
#if VITA_HAS_NEON
    size_t i = 0;
    const uint8x16_t v_ff = vdupq_n_u8(0xFFu);
    for (; i + 16u <= pixel_count; i += 16u) {
        uint8x16x4_t rgba = vld4q_u8(src_rgba + i * 4u);
        uint8x16x4_t bgrx;
        bgrx.val[0] = rgba.val[2];
        bgrx.val[1] = rgba.val[1];
        bgrx.val[2] = rgba.val[0];
        bgrx.val[3] = v_ff;
        vst4q_u8(dst_bgrx + i * 4u, bgrx);
    }
    if (i < pixel_count) {
        vita_video_rgba_to_bgrx_scalar(src_rgba + i * 4u, dst_bgrx + i * 4u, pixel_count - i);
    }
#else
    vita_video_rgba_to_bgrx_scalar(src_rgba, dst_bgrx, pixel_count);
#endif
}

/* ============================================================================
 * 2. RGB565 -> BGRX8888 (bit-exact channel replication)
 * ============================================================================ */

void vita_video_rgb565_to_bgrx_scalar(const uint16_t *src_565, uint8_t *dst_bgrx, size_t pixel_count) {
    for (size_t i = 0; i < pixel_count; ++i) {
        const uint16_t p = src_565[i];
        const uint8_t r5 = (uint8_t)((p >> 11) & 0x1Fu);
        const uint8_t g6 = (uint8_t)((p >> 5)  & 0x3Fu);
        const uint8_t b5 = (uint8_t)(p & 0x1Fu);
        const uint8_t r8 = (uint8_t)((r5 << 3) | (r5 >> 2));
        const uint8_t g8 = (uint8_t)((g6 << 2) | (g6 >> 4));
        const uint8_t b8 = (uint8_t)((b5 << 3) | (b5 >> 2));
        const size_t off = i * 4u;
        dst_bgrx[off + 0] = b8;
        dst_bgrx[off + 1] = g8;
        dst_bgrx[off + 2] = r8;
        dst_bgrx[off + 3] = 0xFFu;
    }
}

void vita_video_rgb565_to_bgrx_neon(const uint16_t *src_565, uint8_t *dst_bgrx, size_t pixel_count) {
#if VITA_HAS_NEON
    size_t i = 0;
    const uint16x8_t mask5 = vdupq_n_u16(0x001Fu);
    const uint16x8_t mask6 = vdupq_n_u16(0x003Fu);
    const uint8x8_t  v_ff  = vdup_n_u8(0xFFu);

    for (; i + 8u <= pixel_count; i += 8u) {
        uint16x8_t p  = vld1q_u16(src_565 + i);
        uint8x8_t  r5 = vmovn_u16(vshrq_n_u16(p, 11));
        uint8x8_t  g6 = vmovn_u16(vandq_u16(vshrq_n_u16(p, 5), mask6));
        uint8x8_t  b5 = vmovn_u16(vandq_u16(p, mask5));

        uint8x8_t r8 = vorr_u8(vshl_n_u8(r5, 3), vshr_n_u8(r5, 2));
        uint8x8_t g8 = vorr_u8(vshl_n_u8(g6, 2), vshr_n_u8(g6, 4));
        uint8x8_t b8 = vorr_u8(vshl_n_u8(b5, 3), vshr_n_u8(b5, 2));

        uint8x8x4_t bgrx;
        bgrx.val[0] = b8;
        bgrx.val[1] = g8;
        bgrx.val[2] = r8;
        bgrx.val[3] = v_ff;
        vst4_u8(dst_bgrx + i * 4u, bgrx);
    }
    if (i < pixel_count) {
        vita_video_rgb565_to_bgrx_scalar(src_565 + i, dst_bgrx + i * 4u, pixel_count - i);
    }
#else
    vita_video_rgb565_to_bgrx_scalar(src_565, dst_bgrx, pixel_count);
#endif
}

/* ============================================================================
 * 3. SNES PPU scanline brightness scale (0..15) + opaque alpha pack
 *    Uses fixed-point scale = (brightness * 255 + 7) / 15 -> 0..255,
 *    computed as ((uint16_t)ch * scale + 128) >> 8 for exact NEON/scalar match.
 * ============================================================================ */

static inline uint8_t ppu_brightness_scale_u8(uint8_t brightness_0_15) {
    if (brightness_0_15 >= 15u) return 255u;
    return (uint8_t)((brightness_0_15 * 255u + 7u) / 15u);
}

void vita_video_ppu_brightness_bgrx_scalar(const uint8_t *src_bgrx, uint8_t *dst_bgrx,
                                           size_t pixel_count, uint8_t brightness_0_15) {
    if (brightness_0_15 >= 15u) {
        for (size_t i = 0; i < pixel_count; ++i) {
            const size_t off = i * 4u;
            dst_bgrx[off + 0] = src_bgrx[off + 0];
            dst_bgrx[off + 1] = src_bgrx[off + 1];
            dst_bgrx[off + 2] = src_bgrx[off + 2];
            dst_bgrx[off + 3] = 0xFFu;
        }
        return;
    }

    const uint16_t scale = ppu_brightness_scale_u8(brightness_0_15);
    for (size_t i = 0; i < pixel_count; ++i) {
        const size_t off = i * 4u;
        dst_bgrx[off + 0] = (uint8_t)(((uint16_t)src_bgrx[off + 0] * scale + 128u) >> 8);
        dst_bgrx[off + 1] = (uint8_t)(((uint16_t)src_bgrx[off + 1] * scale + 128u) >> 8);
        dst_bgrx[off + 2] = (uint8_t)(((uint16_t)src_bgrx[off + 2] * scale + 128u) >> 8);
        dst_bgrx[off + 3] = 0xFFu;
    }
}

void vita_video_ppu_brightness_bgrx_neon(const uint8_t *src_bgrx, uint8_t *dst_bgrx,
                                         size_t pixel_count, uint8_t brightness_0_15) {
#if VITA_HAS_NEON
    size_t i = 0;
    const uint8x16_t v_ff = vdupq_n_u8(0xFFu);

    if (brightness_0_15 >= 15u) {
        for (; i + 16u <= pixel_count; i += 16u) {
            uint8x16x4_t px = vld4q_u8(src_bgrx + i * 4u);
            px.val[3] = v_ff;
            vst4q_u8(dst_bgrx + i * 4u, px);
        }
    } else {
        const uint8x8_t v_scale = vdup_n_u8(ppu_brightness_scale_u8(brightness_0_15));
        for (; i + 16u <= pixel_count; i += 16u) {
            uint8x16x4_t px = vld4q_u8(src_bgrx + i * 4u);
            for (int c = 0; c < 3; ++c) {
                uint16x8_t lo = vmull_u8(vget_low_u8(px.val[c]), v_scale);
                uint16x8_t hi = vmull_u8(vget_high_u8(px.val[c]), v_scale);
                uint8x8_t  rlo = vrshrn_n_u16(lo, 8);
                uint8x8_t  rhi = vrshrn_n_u16(hi, 8);
                px.val[c] = vcombine_u8(rlo, rhi);
            }
            px.val[3] = v_ff;
            vst4q_u8(dst_bgrx + i * 4u, px);
        }
    }
    if (i < pixel_count) {
        vita_video_ppu_brightness_bgrx_scalar(src_bgrx + i * 4u, dst_bgrx + i * 4u,
                                              pixel_count - i, brightness_0_15);
    }
#else
    vita_video_ppu_brightness_bgrx_scalar(src_bgrx, dst_bgrx, pixel_count, brightness_0_15);
#endif
}

/* ============================================================================
 * 4. Stereo int16_t gain + saturating mix (exact match to vqdmulhq_s16 + vqaddq_s16)
 * ============================================================================ */

static inline int16_t q15_mul_exact(int16_t a, int16_t b) {
    /* Matches ARM NEON vqdmulhq_s16: sat16(((int32_t)a * b * 2) >> 16) */
    if (a == -32768 && b == -32768) return 32767;
    int32_t prod = ((int32_t)a * (int32_t)b) << 1;
    return (int16_t)(prod >> 16);
}

static inline int16_t sat_add_s16(int16_t a, int16_t b) {
    int32_t sum = (int32_t)a + (int32_t)b;
    if (sum > 32767) return 32767;
    if (sum < -32768) return -32768;
    return (int16_t)sum;
}

void vita_audio_mix_gain_s16_scalar(const int16_t *src_a, const int16_t *src_b,
                                    int16_t *dst, size_t sample_count, int16_t gain_q15) {
    for (size_t i = 0; i < sample_count; ++i) {
        int16_t scaled = q15_mul_exact(src_a[i], gain_q15);
        dst[i] = sat_add_s16(scaled, src_b[i]);
    }
}

void vita_audio_mix_gain_s16_neon(const int16_t *src_a, const int16_t *src_b,
                                  int16_t *dst, size_t sample_count, int16_t gain_q15) {
#if VITA_HAS_NEON
    size_t i = 0;
    const int16x8_t v_gain = vdupq_n_s16(gain_q15);
    for (; i + 8u <= sample_count; i += 8u) {
        int16x8_t a = vld1q_s16(src_a + i);
        int16x8_t b = vld1q_s16(src_b + i);
        int16x8_t scaled = vqdmulhq_s16(a, v_gain);
        int16x8_t mixed  = vqaddq_s16(scaled, b);
        vst1q_s16(dst + i, mixed);
    }
    if (i < sample_count) {
        vita_audio_mix_gain_s16_scalar(src_a + i, src_b + i, dst + i,
                                       sample_count - i, gain_q15);
    }
#else
    vita_audio_mix_gain_s16_scalar(src_a, src_b, dst, sample_count, gain_q15);
#endif
}

/* ============================================================================
 * 5. Stereo int16_t linear resampler (32040 Hz SNES -> 48000 Hz Vita AudioOut)
 *    Fixed-point Q16.16 phase stepping with exact 15-bit interpolation weight.
 * ============================================================================ */

size_t vita_audio_resample_linear_s16_scalar(const int16_t *src_stereo, size_t src_frames,
                                             int16_t *dst_stereo, size_t dst_frames,
                                             uint32_t src_rate, uint32_t dst_rate) {
    if (!src_stereo || !dst_stereo || src_frames == 0 || dst_frames == 0 || dst_rate == 0) {
        return 0;
    }
    const uint32_t step_q16 = (uint32_t)(((uint64_t)src_rate << 16) / (uint64_t)dst_rate);
    uint32_t phase_q16 = 0;

    for (size_t i = 0; i < dst_frames; ++i) {
        size_t idx0 = (size_t)(phase_q16 >> 16);
        if (idx0 >= src_frames) idx0 = src_frames - 1u;
        size_t idx1 = (idx0 + 1u < src_frames) ? (idx0 + 1u) : idx0;
        int32_t frac_q15 = (int32_t)((phase_q16 & 0xFFFFu) >> 1);

        int32_t l0 = src_stereo[idx0 * 2u + 0];
        int32_t r0 = src_stereo[idx0 * 2u + 1];
        int32_t l1 = src_stereo[idx1 * 2u + 0];
        int32_t r1 = src_stereo[idx1 * 2u + 1];

        dst_stereo[i * 2u + 0] = (int16_t)(l0 + (((l1 - l0) * frac_q15) >> 15));
        dst_stereo[i * 2u + 1] = (int16_t)(r0 + (((r1 - r0) * frac_q15) >> 15));
        phase_q16 += step_q16;
    }
    return dst_frames;
}

size_t vita_audio_resample_linear_s16_neon(const int16_t *src_stereo, size_t src_frames,
                                           int16_t *dst_stereo, size_t dst_frames,
                                           uint32_t src_rate, uint32_t dst_rate) {
#if VITA_HAS_NEON
    if (!src_stereo || !dst_stereo || src_frames == 0 || dst_frames == 0 || dst_rate == 0) {
        return 0;
    }
    const uint32_t step_q16 = (uint32_t)(((uint64_t)src_rate << 16) / (uint64_t)dst_rate);
    uint32_t phase_q16 = 0;
    size_t i = 0;

    /* Vectorize 4 stereo output frames (8 int16 lanes) per NEON iteration */
    for (; i + 4u <= dst_frames; i += 4u) {
        int16_t s0[8];
        int16_t s1[8];
        int16_t w[8];

        for (size_t k = 0; k < 4u; ++k) {
            size_t idx0 = (size_t)(phase_q16 >> 16);
            if (idx0 >= src_frames) idx0 = src_frames - 1u;
            size_t idx1 = (idx0 + 1u < src_frames) ? (idx0 + 1u) : idx0;
            int16_t frac_q15 = (int16_t)((phase_q16 & 0xFFFFu) >> 1);

            s0[k * 2u + 0] = src_stereo[idx0 * 2u + 0];
            s0[k * 2u + 1] = src_stereo[idx0 * 2u + 1];
            s1[k * 2u + 0] = src_stereo[idx1 * 2u + 0];
            s1[k * 2u + 1] = src_stereo[idx1 * 2u + 1];
            w[k * 2u + 0]  = frac_q15;
            w[k * 2u + 1]  = frac_q15;
            phase_q16 += step_q16;
        }

        int16x8_t v0   = vld1q_s16(s0);
        int16x8_t v1   = vld1q_s16(s1);
        int16x8_t vw   = vld1q_s16(w);

        /* Compute diff in 32-bit to avoid int16 overflow on full-scale swing */
        int32x4_t d_lo = vsubl_s16(vget_low_s16(v1), vget_low_s16(v0));
        int32x4_t d_hi = vsubl_s16(vget_high_s16(v1), vget_high_s16(v0));
        int32x4_t w_lo = vmovl_s16(vget_low_s16(vw));
        int32x4_t w_hi = vmovl_s16(vget_high_s16(vw));

        int32x4_t p_lo = vshrq_n_s32(vmulq_s32(d_lo, w_lo), 15);
        int32x4_t p_hi = vshrq_n_s32(vmulq_s32(d_hi, w_hi), 15);

        int16x8_t out  = vaddq_s16(v0, vcombine_s16(vmovn_s32(p_lo), vmovn_s32(p_hi)));
        vst1q_s16(dst_stereo + i * 2u, out);
    }

    for (; i < dst_frames; ++i) {
        size_t idx0 = (size_t)(phase_q16 >> 16);
        if (idx0 >= src_frames) idx0 = src_frames - 1u;
        size_t idx1 = (idx0 + 1u < src_frames) ? (idx0 + 1u) : idx0;
        int32_t frac_q15 = (int32_t)((phase_q16 & 0xFFFFu) >> 1);

        int32_t l0 = src_stereo[idx0 * 2u + 0];
        int32_t r0 = src_stereo[idx0 * 2u + 1];
        int32_t l1 = src_stereo[idx1 * 2u + 0];
        int32_t r1 = src_stereo[idx1 * 2u + 1];

        dst_stereo[i * 2u + 0] = (int16_t)(l0 + (((l1 - l0) * frac_q15) >> 15));
        dst_stereo[i * 2u + 1] = (int16_t)(r0 + (((r1 - r0) * frac_q15) >> 15));
        phase_q16 += step_q16;
    }
    return dst_frames;
#else
    return vita_audio_resample_linear_s16_scalar(src_stereo, src_frames,
                                                 dst_stereo, dst_frames,
                                                 src_rate, dst_rate);
#endif
}
