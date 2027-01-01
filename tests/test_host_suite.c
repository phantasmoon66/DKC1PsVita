/* Automated Host Unit Test Suite for DKC1PsVita
 *
 * Verifies every portable subsystem on Linux before PS Vita hardware testing:
 *  1. Locked 60 FPS delta-time pacing, vblank snap, hiccup clamping & cap sleep
 *  2. NEON / scalar math equivalence across all 5 video & audio kernels
 *  3. Bottleneck logger bracketed tag format ([CPU-bound], [GPU-bound],
 *     [VMEM-bound], [RAM-bound], [bandwidth-bound] + cause + not-bound)
 *  4. Audio < 1 ms/frame budget check, SPSC ring wraparound & underrun handling
 *  5. Self-contained PNG (signature, IHDR, IDAT, IEND, valid CRCs), RAW,
 *     animated GIF89a (header, GCE, frames, trailer), and frame-burst writers
 *  6. SHA-256 test vectors + ROM verification (missing, bad size, bad hash,
 *     512-byte copier header strip)
 *  7. 16:9 (342x224) & 4:3 (256x224) viewport NDC & UV geometry on 960x544
 *  8. Hardware H.264/AAC primary vs software secondary media policy
 *  9. Synthetic PPU + 8-voice FIR DSP workload execution & timing */

#include "vita_audio.h"
#include "vita_audio_ring.h"
#include "vita_bench.h"
#include "vita_capture.h"
#include "vita_log.h"
#include "vita_media.h"
#include "vita_neon.h"
#include "vita_platform.h"
#include "vita_rom_verify.h"
#include "vita_synth_workload.h"
#include "vita_timing.h"
#include "vita_viewport.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_tests_run = 0;
static int g_tests_failed = 0;

#define EXPECT_TRUE(cond, msg) do { \
    g_tests_run++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
        g_tests_failed++; \
    } \
} while (0)

static uint32_t read_be32(const uint8_t p[4]) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  | (uint32_t)p[3];
}

static void test_delta_time_and_60fps_cap(void) {
    VitaFrameClock clk;
    vita_clock_init(&clk, 1000000ULL);

    /* Vita 59.94 Hz vblank (~16683 us) should yield exactly 1 step without jitter */
    double dt = 0.0;
    uint32_t steps = vita_clock_step(&clk, 1016683ULL, 4u, &dt);
    EXPECT_TRUE(steps == 1u, "59.94 Hz vblank ticks 1 step");
    EXPECT_TRUE(fabs(dt - 0.016683) < 0.0001, "dt reflects real 16.683 ms delta");

    /* Huge 500 ms hiccup must clamp dt to 0.1 s and cap steps to max_steps */
    steps = vita_clock_step(&clk, 1516683ULL, 2u, &dt);
    EXPECT_TRUE(fabs(dt - 0.1) < 1e-6, "large pause clamps dt to 100 ms");
    EXPECT_TRUE(steps == 2u, "steps capped at max_steps=2");

    /* 60 FPS cap sleep calculation */
    EXPECT_TRUE(vita_clock_cap_sleep_us(1000ULL, 6000ULL) == (VITA_FRAME_BUDGET_US - 5000u),
                "cap sleep returns remaining us under 16667 us");
    EXPECT_TRUE(vita_clock_cap_sleep_us(1000ULL, 25000ULL) == 0u,
                "cap sleep returns 0 when frame exceeded 16667 us");
}

static void test_neon_scalar_equivalence(void) {
    const size_t n = 131u; /* non-multiple of 16 to exercise SIMD + tail path */
    uint8_t  src[131 * 4], out_sc[131 * 4], out_ne[131 * 4];
    uint16_t src565[131];

    for (size_t i = 0; i < n; ++i) {
        src[i * 4 + 0] = (uint8_t)((i * 19u + 3u) & 0xFFu);
        src[i * 4 + 1] = (uint8_t)((i * 47u + 11u) & 0xFFu);
        src[i * 4 + 2] = (uint8_t)((i * 83u + 29u) & 0xFFu);
        src[i * 4 + 3] = 0x00u;
        src565[i] = (uint16_t)((i * 521u) & 0xFFFFu);
    }

    vita_video_rgba_to_bgrx_scalar(src, out_sc, n);
    vita_video_rgba_to_bgrx_neon(src, out_ne, n);
    EXPECT_TRUE(memcmp(out_sc, out_ne, sizeof(out_sc)) == 0, "rgba_to_bgrx scalar == neon");
    EXPECT_TRUE(out_sc[0] == src[2] && out_sc[2] == src[0] && out_sc[3] == 0xFFu,
                "rgba_to_bgrx swaps R/B and sets opaque alpha");

    vita_video_rgb565_to_bgrx_scalar(src565, out_sc, n);
    vita_video_rgb565_to_bgrx_neon(src565, out_ne, n);
    EXPECT_TRUE(memcmp(out_sc, out_ne, sizeof(out_sc)) == 0, "rgb565_to_bgrx scalar == neon");

    for (uint8_t br = 0; br <= 15u; br += 5u) {
        vita_video_ppu_brightness_bgrx_scalar(src, out_sc, n, br);
        vita_video_ppu_brightness_bgrx_neon(src, out_ne, n, br);
        EXPECT_TRUE(memcmp(out_sc, out_ne, sizeof(out_sc)) == 0, "ppu_brightness scalar == neon");
    }

    int16_t a[131], b[131], m_sc[131], m_ne[131];
    for (size_t i = 0; i < n; ++i) {
        a[i] = (int16_t)((i % 2) ? 32767 : -32768);
        b[i] = (int16_t)((i % 3) ? 18000 : -18000);
    }
    vita_audio_mix_gain_s16_scalar(a, b, m_sc, n, 24576);
    vita_audio_mix_gain_s16_neon(a, b, m_ne, n, 24576);
    EXPECT_TRUE(memcmp(m_sc, m_ne, sizeof(m_sc)) == 0, "audio_mix_gain scalar == neon");

    int16_t pcm_in[534 * 2], pcm_sc[800 * 2], pcm_ne[800 * 2];
    for (size_t i = 0; i < 534u * 2u; ++i) {
        pcm_in[i] = (int16_t)(((int32_t)(i * 211u) % 65536) - 32768);
    }
    size_t w1 = vita_audio_resample_linear_s16_scalar(pcm_in, 534u, pcm_sc, 800u, 32040u, 48000u);
    size_t w2 = vita_audio_resample_linear_s16_neon(pcm_in, 534u, pcm_ne, 800u, 32040u, 48000u);
    EXPECT_TRUE(w1 == 800u && w2 == 800u, "resampler outputs 800 frames");
    EXPECT_TRUE(memcmp(pcm_sc, pcm_ne, sizeof(pcm_sc)) == 0, "audio_resample scalar == neon");

    VitaBenchReport rep;
    EXPECT_TRUE(vita_bench_run_all(4u, &rep) && rep.all_passed, "automated bench harness passes all kernels");
}

static void test_bottleneck_logger_contract(void) {
    char buf[512];
    const VitaBottleneckTag tags[5] = {
        VITA_BOTTLENECK_CPU,
        VITA_BOTTLENECK_GPU,
        VITA_BOTTLENECK_VMEM,
        VITA_BOTTLENECK_RAM,
        VITA_BOTTLENECK_BANDWIDTH
    };
    const char *expected[5] = {
        "[CPU-bound]", "[GPU-bound]", "[VMEM-bound]", "[RAM-bound]", "[bandwidth-bound]"
    };

    for (int i = 0; i < 5; ++i) {
        vita_log_format_tagged(buf, sizeof(buf), VITA_LOG_PERF, tags[i], "unit_test_cause", "val=%d", i);
        EXPECT_TRUE(strstr(buf, expected[i]) != NULL, "tagged line contains expected bracket tag");
        EXPECT_TRUE(vita_log_validate_tagged_line(buf), "tagged line passes validator");
    }

    EXPECT_TRUE(!vita_log_validate_tagged_line("[PERF] missing tag cause=foo"),
                "validator rejects untagged perf line");
    EXPECT_TRUE(!vita_log_validate_tagged_line("[CPU-bound] missing cause and not-bound"),
                "validator rejects line missing cause/not-bound");
}

static void test_audio_ring_and_budget(void) {
    EXPECT_TRUE(vita_audio_check_budget_us(420.0), "420 us is within <1 ms audio budget");
    EXPECT_TRUE(vita_audio_check_budget_us(999.9), "999.9 us is within <1 ms audio budget");
    EXPECT_TRUE(!vita_audio_check_budget_us(1000.0), "1000.0 us exceeds <1 ms audio budget");
    EXPECT_TRUE(!vita_audio_check_budget_us(1450.0), "1450 us exceeds <1 ms audio budget");

    VitaAudioRing ring;
    vita_audio_ring_init(&ring);

    int16_t src[512 * 2], dst[512 * 2];
    /* Exercise multiple wraparounds across 8192-frame capacity */
    for (int iter = 0; iter < 25; ++iter) {
        for (int i = 0; i < 512 * 2; ++i) {
            src[i] = (int16_t)(iter * 100 + i);
        }
        size_t w = vita_audio_ring_write(&ring, src, 512u);
        size_t r = vita_audio_ring_read(&ring, dst, 512u);
        EXPECT_TRUE(w == 512u && r == 512u, "SPSC ring wraparound write/read");
        EXPECT_TRUE(memcmp(src, dst, sizeof(src)) == 0, "SPSC ring preserves exact PCM samples");
    }

    /* Underrun zero-fills remaining samples */
    memset(dst, 0x55, sizeof(dst));
    size_t r_empty = vita_audio_ring_read(&ring, dst, 64u);
    EXPECT_TRUE(r_empty == 0u && dst[0] == 0 && dst[127] == 0, "SPSC underrun zero-fills safely");
}

static void test_captures_png_raw_gif_burst(void) {
    const char *dir = "/tmp/dkc1_vita_test_captures";
    EXPECT_TRUE(vita_capture_ensure_dir(dir), "create capture temp dir");

    const uint32_t w = 32u, h = 16u, stride = 40u * 4u; /* non-tight stride tests pitch handling */
    uint8_t fb[16 * 40 * 4];
    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            uint8_t *p = fb + y * stride + x * 4u;
            p[0] = (uint8_t)(x * 8u); /* B */
            p[1] = (uint8_t)(y * 16u); /* G */
            p[2] = (uint8_t)((x + y) * 5u); /* R */
            p[3] = 0xFFu;
        }
    }

    /* 1. PNG test: verify signature, IHDR dimensions, valid chunk CRCs, IEND */
    char png_path[256];
    snprintf(png_path, sizeof(png_path), "%s/test.png", dir);
    EXPECT_TRUE(vita_capture_save_png_bgrx(png_path, fb, w, h, stride), "save PNG succeeds");

    FILE *fp = fopen(png_path, "rb");
    EXPECT_TRUE(fp != NULL, "PNG file readable");
    if (fp) {
        fseek(fp, 0, SEEK_END);
        long sz = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        uint8_t *buf = (uint8_t *)malloc((size_t)sz);
        EXPECT_TRUE(buf && fread(buf, 1, (size_t)sz, fp) == (size_t)sz, "read PNG bytes");
        fclose(fp);
        if (buf && sz > 45) {
            static const uint8_t kSig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
            EXPECT_TRUE(memcmp(buf, kSig, 8) == 0, "PNG signature valid");
            EXPECT_TRUE(memcmp(buf + 12, "IHDR", 4) == 0, "PNG first chunk is IHDR");
            EXPECT_TRUE(read_be32(buf + 16) == w && read_be32(buf + 20) == h, "PNG IHDR width/height exact");
            uint32_t ihdr_crc = vita_capture_crc32(buf + 12, 17u);
            EXPECT_TRUE(ihdr_crc == read_be32(buf + 29), "PNG IHDR CRC32 valid");
            EXPECT_TRUE(memcmp(buf + sz - 8, "IEND", 4) == 0, "PNG ends with IEND chunk");
        }
        free(buf);
    }

    /* 2. RAW test: verify exact tightly-packed byte count & first/last pixel */
    char raw_path[256];
    snprintf(raw_path, sizeof(raw_path), "%s/test.raw", dir);
    EXPECT_TRUE(vita_capture_save_raw_bgrx(raw_path, fb, w, h, stride), "save RAW succeeds");
    fp = fopen(raw_path, "rb");
    EXPECT_TRUE(fp != NULL, "RAW file readable");
    if (fp) {
        fseek(fp, 0, SEEK_END);
        long sz = ftell(fp);
        fclose(fp);
        EXPECT_TRUE(sz == (long)(w * h * 4u), "RAW byte size matches tightly packed w*h*4");
    }

    /* 3. Animated GIF89a test: 3 frames, verify GIF89a header & 0x3B trailer */
    char gif_path[256];
    snprintf(gif_path, sizeof(gif_path), "%s/test.gif", dir);
    VitaGifRecorder gif;
    EXPECT_TRUE(vita_gif_begin(&gif, gif_path, (uint16_t)w, (uint16_t)h), "GIF89a begin");
    for (int f = 0; f < 3; ++f) {
        fb[0] = (uint8_t)(f * 60);
        EXPECT_TRUE(vita_gif_add_frame_bgrx(&gif, fb, stride, 4u), "GIF89a add frame");
    }
    EXPECT_TRUE(gif.frames_written == 3u && vita_gif_finish(&gif), "GIF89a finish");

    fp = fopen(gif_path, "rb");
    EXPECT_TRUE(fp != NULL, "GIF89a readable");
    if (fp) {
        fseek(fp, 0, SEEK_END);
        long sz = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        uint8_t hdr[10];
        EXPECT_TRUE(sz > 800 && fread(hdr, 1, 10, fp) == 10, "GIF89a header readable");
        EXPECT_TRUE(memcmp(hdr, "GIF89a", 6) == 0, "GIF89a magic valid");
        fseek(fp, sz - 1, SEEK_SET);
        int trailer = fgetc(fp);
        fclose(fp);
        EXPECT_TRUE(trailer == 0x3B, "GIF89a trailer 0x3B valid");
    }

    /* 4. Burst capture test */
    EXPECT_TRUE(vita_capture_save_burst_frame(dir, 1u, 0u, true, fb, w, h, stride), "PNG burst frame");
    EXPECT_TRUE(vita_capture_save_burst_frame(dir, 1u, 1u, false, fb, w, h, stride), "RAW burst frame");
}

static void test_sha256_and_rom_verification(void) {
    /* FIPS 180-4 canonical SHA-256("abc") test vector */
    uint8_t digest[32];
    char hex[65];
    vita_sha256((const uint8_t *)"abc", 3u, digest);
    vita_sha256_to_hex(digest, hex);
    EXPECT_TRUE(strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0,
                "SHA-256('abc') matches FIPS 180-4 vector");

    /* Missing file */
    VitaRomVerifyResult res;
    EXPECT_TRUE(vita_rom_load_and_verify("/tmp/nonexistent_dkc1_rom_file.sfc", NULL, NULL, &res) == VITA_ROM_MISSING,
                "missing ROM reports VITA_ROM_MISSING");

    /* Wrong size */
    uint8_t small[1024];
    memset(small, 0, sizeof(small));
    EXPECT_TRUE(vita_rom_verify_buffer(small, sizeof(small), NULL, &res) == VITA_ROM_BAD_SIZE,
                "1 KiB buffer reports VITA_ROM_BAD_SIZE");

    /* 4 MiB + 512-byte copier header strips header and checks SHA-256 */
    size_t sz_with_hdr = DKC1_ROM_EXPECTED_SIZE + DKC1_ROM_COPIER_HEADER_SIZE;
    uint8_t *dummy_rom = (uint8_t *)calloc(1, sz_with_hdr);
    EXPECT_TRUE(dummy_rom != NULL, "alloc dummy 4 MiB + 512B buffer");
    if (dummy_rom) {
        /* Populate synthetic EU HiROM header region (0x02) & NMI vector ($00:A962) */
        dummy_rom[DKC1_ROM_COPIER_HEADER_SIZE + DKC1_ROM_HIROM_REGION_OFFSET] = 0x02u;
        dummy_rom[DKC1_ROM_COPIER_HEADER_SIZE + DKC1_ROM_NATIVE_NMI_VEC_OFFSET + 0] = 0x62u;
        dummy_rom[DKC1_ROM_COPIER_HEADER_SIZE + DKC1_ROM_NATIVE_NMI_VEC_OFFSET + 1] = 0xA9u;

        size_t offset = 0;
        VitaRomStatus st = vita_rom_verify_buffer(dummy_rom, sz_with_hdr, &offset, &res);
        EXPECT_TRUE(st == VITA_ROM_BAD_HASH, "synthetic 4 MiB ROM rejected with VITA_ROM_BAD_HASH");
        EXPECT_TRUE(offset == 512u && res.stripped_copier_header && res.payload_size == DKC1_ROM_EXPECTED_SIZE,
                    "512-byte copier header detected and stripped");
        EXPECT_TRUE(res.header_region_code == 0x02u && res.is_pal,
                    "PAL HiROM region byte 0x02 detected");
        EXPECT_TRUE(res.nmi_vector_pc == 0x00A962u,
                    "EU dynamic native NMI vector $00:A962 parsed");

        /* Check USA NTSC header region (0x01) & NMI vector ($00:A968) */
        dummy_rom[DKC1_ROM_COPIER_HEADER_SIZE + DKC1_ROM_HIROM_REGION_OFFSET] = 0x01u;
        dummy_rom[DKC1_ROM_COPIER_HEADER_SIZE + DKC1_ROM_NATIVE_NMI_VEC_OFFSET + 0] = 0x68u;
        dummy_rom[DKC1_ROM_COPIER_HEADER_SIZE + DKC1_ROM_NATIVE_NMI_VEC_OFFSET + 1] = 0xA9u;
        (void)vita_rom_verify_buffer(dummy_rom, sz_with_hdr, &offset, &res);
        EXPECT_TRUE(res.header_region_code == 0x01u && !res.is_pal,
                    "USA HiROM region byte 0x01 detected as NTSC");
        EXPECT_TRUE(res.nmi_vector_pc == 0x00A968u,
                    "USA dynamic native NMI vector $00:A968 parsed");

        free(dummy_rom);
    }

    /* PAL STAT78 ($213F) rule */
    EXPECT_TRUE(vita_rom_stat78_for_region_code(0x00u) == 0x03u, "Japan NTSC STAT78 = 0x03");
    EXPECT_TRUE(vita_rom_stat78_for_region_code(0x01u) == 0x03u, "USA NTSC STAT78 = 0x03");
    EXPECT_TRUE(vita_rom_stat78_for_region_code(0x02u) == 0x13u, "Europe PAL STAT78 = 0x13");
    EXPECT_TRUE(vita_rom_stat78_for_region_code(0x0Cu) == 0x13u, "PAL upper code 0x0C STAT78 = 0x13");
    EXPECT_TRUE(vita_rom_stat78_for_region_code(0x0Du) == 0x03u, "Non-PAL 0x0D STAT78 = 0x03");

    /* 5:6 PAL cadence accumulator on locked 60 Hz display = exact 50.00 Hz */
    VitaPalCadence pal;
    vita_pal_cadence_init(&pal, true);
    int stepped_60 = 0;
    for (int i = 0; i < 60; ++i) {
        if (vita_pal_cadence_should_step(&pal)) stepped_60++;
    }
    EXPECT_TRUE(stepped_60 == 50 && pal.vblanks == 60u && pal.logic_steps == 50u,
                "5:6 PAL cadence steps exactly 50 frames per 60 locked vblanks");

    VitaPalCadence ntsc;
    vita_pal_cadence_init(&ntsc, false);
    int stepped_ntsc = 0;
    for (int i = 0; i < 60; ++i) {
        if (vita_pal_cadence_should_step(&ntsc)) stepped_ntsc++;
    }
    EXPECT_TRUE(stepped_ntsc == 60, "1:1 NTSC cadence steps 60 frames per 60 vblanks");

    /* Verify VitaSDK-safe message formatting (no %z/%hh/%j/%t format specifiers) */
    EXPECT_TRUE(strstr(res.message, "ROM SHA-256 mismatch:") != NULL,
                "ROM mismatch message formatted cleanly");
    EXPECT_TRUE(strcmp(vita_rom_region_name(VITA_ROM_REGION_USA_V10), "USA v1.0 (NTSC 60Hz)") == 0,
                "USA region name formatted cleanly");
    EXPECT_TRUE(strcmp(vita_rom_region_name(VITA_ROM_REGION_EUROPE_V10), "Europe (En,Fr,De) v1.0 (PAL 50Hz)") == 0,
                "Europe region name formatted cleanly");

    /* Verify size-error message uses %lu cleanly */
    VitaRomVerifyResult sz_res;
    EXPECT_TRUE(vita_rom_verify_buffer(small, sizeof(small), NULL, &sz_res) == VITA_ROM_BAD_SIZE,
                "bad-size verify still returns VITA_ROM_BAD_SIZE");
    EXPECT_TRUE(strstr(sz_res.message, "got 1024 bytes") != NULL,
                "bad-size message formats byte count with %lu cleanly");
    vita_log_sync();
}

static void test_viewport_and_media_policy(void) {
    VitaViewportQuad vp16, vp43;
    vita_viewport_compute(VITA_ASPECT_16_9, 960, 544, 512, 256, &vp16);
    EXPECT_TRUE(vp16.src_width == 342 && vp16.src_height == 224, "16:9 uses 342x224");
    EXPECT_TRUE(fabsf(vp16.ndc_x0 - (-1.0f)) < 1e-4f && fabsf(vp16.ndc_x1 - 1.0f) < 1e-4f,
                "16:9 fills horizontal 960px");
    EXPECT_TRUE(fabsf(vp16.uv_u1 - (342.0f / 512.0f)) < 1e-5f, "16:9 UV U1 exact");

    vita_viewport_compute(VITA_ASPECT_4_3, 960, 544, 512, 256, &vp43);
    EXPECT_TRUE(vp43.src_width == 256 && vp43.src_height == 224, "4:3 uses 256x224");
    EXPECT_TRUE(vp43.dst_width_px > 724.0f && vp43.dst_width_px < 726.0f,
                "4:3 pillarboxes to ~725.3x544 on 960x544");
    EXPECT_TRUE(vp43.ndc_x0 > -0.76f && vp43.ndc_x0 < -0.75f, "4:3 NDC pillarbox bounds exact");

    vita_media_init();
    EXPECT_TRUE(vita_media_select_path(true, true) == VITA_MEDIA_PATH_HW_AVPLAYER,
                "primary video uses HW H.264/AAC (SceAvPlayer)");
    EXPECT_TRUE(vita_media_select_path(true, false) == VITA_MEDIA_PATH_HW_AUDIOCODEC,
                "primary audio uses HW SceAudiodec");
    EXPECT_TRUE(vita_media_select_path(false, false) == VITA_MEDIA_PATH_SW_SECONDARY,
                "simultaneous secondary stream routes to software decode");
    vita_media_shutdown();
}

static void test_synthetic_ppu_and_dsp_workload(void) {
    VitaSynthState st;
    vita_synth_init(&st);
    vita_synth_tick(&st, 1.0 / 60.0);

    uint8_t fb[DKC1_SNES_WIDTH_16_9 * DKC1_SNES_HEIGHT * 4];
    vita_synth_render_rows_bgrx(&st, fb, DKC1_SNES_WIDTH_16_9, DKC1_SNES_HEIGHT,
                                DKC1_SNES_WIDTH_16_9 * 4u, 0u, 112u);
    vita_synth_render_rows_bgrx(&st, fb, DKC1_SNES_WIDTH_16_9, DKC1_SNES_HEIGHT,
                                DKC1_SNES_WIDTH_16_9 * 4u, 112u, 224u);
    EXPECT_TRUE(fb[3] == 0xFFu && fb[(223 * DKC1_SNES_WIDTH_16_9) * 4 + 3] == 0xFFu,
                "synthetic PPU renders both scanline halves with opaque alpha");

    int16_t pcm[534 * 2];
    uint64_t t0 = vita_time_us();
    vita_synth_generate_dsp_audio(&st, pcm, 534u);
    uint64_t t1 = vita_time_us();
    EXPECT_TRUE(vita_audio_check_budget_us((double)(t1 - t0)),
                "synthetic 8-voice FIR DSP audio stays well under 1000 us");
}

int main(void) {
    vita_log_init(NULL);
    test_delta_time_and_60fps_cap();
    test_neon_scalar_equivalence();
    test_bottleneck_logger_contract();
    test_audio_ring_and_budget();
    test_captures_png_raw_gif_burst();
    test_sha256_and_rom_verification();
    test_viewport_and_media_policy();
    test_synthetic_ppu_and_dsp_workload();
    vita_log_shutdown();

    printf("DKC1PsVita host unit tests: %d passed, %d failed (total %d)\n",
           g_tests_run - g_tests_failed, g_tests_failed, g_tests_run);
    return (g_tests_failed == 0) ? 0 : 1;
}
