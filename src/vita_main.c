/* DKC1PsVita — Native PlayStation Vita Port of Donkey Kong Country 1
 *
 * Supports dual verified retail regions (user-supplied external ROM on ux0:):
 *  - USA v1.0 (NTSC 60 Hz, NMI $00:A968, 16:9 342x224 widescreen default)
 *  - Europe (En,Fr,De) v1.0 (PAL 50 Hz, NMI $00:A962, 4:3 256x224 default,
 *    5:6 PAL cadence on locked 60 Hz display for exact 50.00 Hz speed)
 *
 * Build modes:
 *  - DKC1_VITA_HAS_ENGINE=0: Standalone ROM-less bring-up / smoke & benchmark VPK
 *  - DKC1_VITA_HAS_ENGINE=1, DKC1_VITA_HAS_GENERATED=0: EngineStub link-check VPK
 *  - DKC1_VITA_HAS_ENGINE=1, DKC1_VITA_HAS_GENERATED=1: Full playable VPK (USA or EU) */

#include "vita_audio.h"
#include "vita_bench.h"
#include "vita_capture.h"
#include "vita_cpu.h"
#include "vita_gxm.h"
#include "vita_input.h"
#include "vita_log.h"
#include "vita_media.h"
#include "vita_memory.h"
#include "vita_neon.h"
#include "vita_platform.h"
#include "vita_rom_verify.h"
#include "vita_synth_workload.h"
#include "vita_timing.h"
#include "vita_viewport.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __vita__
#include <psp2/kernel/processmgr.h>
#include <psp2/types.h>

/* 1 MiB main thread stack: safe headroom for libshacccg, SnesInit, and PPU/DSP. */
const SceSize sceUserMainThreadStackSize = 1024u * 1024u;
#endif

#if defined(DKC1_VITA_HAS_ENGINE) && DKC1_VITA_HAS_ENGINE
#include "common_cpu_infra.h"
#include "common_rtl.h"
#include "desktop_sram.h"
#include "dkc1_game.h"
#include "dkc1_video.h"

extern void vita_host_bridge_init(void);
extern void vita_host_bridge_shutdown(void);
#endif

typedef struct ParallelSynthCtx {
    const VitaSynthState *synth;
    uint8_t              *dst_bgrx;
    uint32_t              width;
    uint32_t              height;
    uint32_t              stride_bytes;
} ParallelSynthCtx;

static void synth_row_worker(uint32_t y_start, uint32_t y_end, void *user_ctx) {
    ParallelSynthCtx *ctx = (ParallelSynthCtx *)user_ctx;
    vita_synth_render_rows_bgrx(ctx->synth, ctx->dst_bgrx,
                                ctx->width, ctx->height, ctx->stride_bytes,
                                y_start, y_end);
}

#if defined(DKC1_VITA_HAS_ENGINE) && DKC1_VITA_HAS_ENGINE && defined(DKC1_VITA_HAS_GENERATED) && DKC1_VITA_HAS_GENERATED
typedef struct ParallelBlitCtx {
    const uint8_t *src_bgrx;
    uint32_t       src_stride;
    uint8_t       *dst_bgrx;
    uint32_t       dst_stride;
    uint32_t       width;
} ParallelBlitCtx;

static void ppu_row_pack_worker(uint32_t y_start, uint32_t y_end, void *user_ctx) {
    ParallelBlitCtx *ctx = (ParallelBlitCtx *)user_ctx;
    for (uint32_t y = y_start; y < y_end; ++y) {
        const uint8_t *src = ctx->src_bgrx + (size_t)y * ctx->src_stride;
        uint8_t       *dst = ctx->dst_bgrx + (size_t)y * ctx->dst_stride;
        /* Pack alpha=0xFF cleanly via ARM NEON into GPU linear texture row */
        vita_video_ppu_brightness_bgrx_neon(src, dst, ctx->width, 15u);
    }
}
#endif

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;

    /* 1. Initialize DMR memory growth FIRST before large heap/CDRAM allocations */
    vita_log_init(VITA_LOG_PATH);
    vita_log_info("DKC1PsVita boot: build=%s engine=%d generated=%d neon=%s",
#ifdef DKC1_BUILD_CONFIG
                  DKC1_BUILD_CONFIG,
#else
                  "vita-smoke",
#endif
#if defined(DKC1_VITA_HAS_ENGINE) && DKC1_VITA_HAS_ENGINE
                  1,
#else
                  0,
#endif
#if defined(DKC1_VITA_HAS_GENERATED) && DKC1_VITA_HAS_GENERATED
                  1,
#else
                  0,
#endif
                  vita_neon_available() ? "ARM_NEON" : "scalar");

    vita_memory_init();
    vita_cpu_init();
    vita_media_init();
    vita_input_init();

    if (!vita_gxm_init()) {
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_GPU, "fatal_gxm_init",
                        "native sceGxm initialization failed; exiting cleanly");
        vita_media_shutdown();
        vita_cpu_shutdown();
        vita_log_shutdown();
#ifdef __vita__
        sceKernelExitProcess(1);
#endif
        return 1;
    }

    (void)vita_audio_init();

    /* 2. Run automated ARM NEON vs scalar verification & timing benchmark at boot */
    vita_log_info("Boot step: running ARM NEON vs scalar benchmark...");
    VitaBenchReport bench_report;
    (void)vita_bench_run_all(30u, &bench_report);

    /* 3. Verify user-supplied ROM at ux0:data/DKC1PsVita/dkc1.sfc (or dkc1_eu.sfc) */
    vita_log_info("Boot step: checking ROM at %s / %s...", VITA_ROM_PATH, VITA_ROM_EU_FALLBACK_PATH);
    uint8_t *rom_data = NULL;
    size_t   rom_size = 0;
    VitaRomVerifyResult rom_res;
    const char *loaded_rom_path = VITA_ROM_PATH;
    VitaRomStatus rom_status = vita_rom_load_and_verify(VITA_ROM_PATH, &rom_data, &rom_size, &rom_res);
    if (rom_status == VITA_ROM_MISSING) {
        VitaRomVerifyResult eu_res;
        VitaRomStatus eu_st = vita_rom_load_and_verify(VITA_ROM_EU_FALLBACK_PATH, &rom_data, &rom_size, &eu_res);
        if (eu_st != VITA_ROM_MISSING) {
            rom_status = eu_st;
            rom_res = eu_res;
            loaded_rom_path = VITA_ROM_EU_FALLBACK_PATH;
        }
    }

    if (rom_status == VITA_ROM_OK) {
        vita_memory_note_ram_alloc(rom_size);
        vita_log_info("ROM verified at %s: %s (sha256=%.16s... stat78=0x%02X widescreen=%s)",
                      loaded_rom_path,
                      rom_res.message,
                      rom_res.sha256_hex,
                      (unsigned)vita_rom_stat78_for_region_code(rom_res.header_region_code),
                      rom_res.supports_widescreen ? "16:9" : "4:3");
    } else {
        vita_log_tagged(VITA_LOG_WARN, VITA_BOTTLENECK_BANDWIDTH, "rom_verification_fallback_smoke",
                        "%s; running ROM-less bring-up workload", rom_res.message);
    }
    vita_log_sync();

    /* Default aspect & PAL pacing based on verified ROM (or build target default) */
    bool default_widescreen = true;
    bool default_pal_50hz   = false;
#if defined(DKC1_VITA_DEFAULT_EU) && DKC1_VITA_DEFAULT_EU
    default_widescreen = false;
    default_pal_50hz   = true;
#endif
    if (rom_status == VITA_ROM_OK) {
        default_widescreen = rom_res.supports_widescreen;
        default_pal_50hz   = rom_res.is_pal;
    }

    VitaAspectMode  aspect_mode  = default_widescreen ? VITA_ASPECT_16_9 : VITA_ASPECT_4_3;
    VitaScalingMode scaling_mode = VITA_SCALE_SHARP_BILINEAR;

    VitaPalCadence pal_cadence;
    vita_pal_cadence_init(&pal_cadence, default_pal_50hz);
    vita_log_info("Display locked to 60 Hz vblank | game cadence=%s | default aspect=%s",
                  pal_cadence.enabled_50hz ? "50Hz PAL (5:6 cadence)" : "60Hz NTSC (1:1)",
                  vita_aspect_mode_name(aspect_mode));

    bool running_full_game = false;
#if defined(DKC1_VITA_HAS_ENGINE) && DKC1_VITA_HAS_ENGINE
    vita_host_bridge_init();
    RtlRegisterGame(Dkc1GameInfo());
    Dkc1VideoSetWidescreen(default_widescreen);
    Dkc1VideoSetAspect(default_widescreen ? kDkc1VideoAspect16x9 : kDkc1VideoAspectNative);
#if defined(DKC1_VITA_HAS_GENERATED) && DKC1_VITA_HAS_GENERATED
    Dkc1SramStore sram_store;
    memset(&sram_store, 0, sizeof(sram_store));
    uint8_t *ppu_pixels = NULL;
    if (rom_status == VITA_ROM_OK && rom_data != NULL) {
        vita_log_info("Boot step: initializing SnesInit & Dkc1SramLoad...");
        vita_log_sync();
        Dkc1VideoSetRom(rom_data, rom_size);
        if (SnesInit(rom_data, (int)rom_size) != NULL) {
            RtlSetAudioOutputRate((int)DKC1_SNES_AUDIO_RATE);
            char sram_err[192];
            bool sram_ok = Dkc1SramLoad(&sram_store, g_sram, (size_t)g_sram_size, sram_err, sizeof(sram_err));
            vita_log_info("Boot step: SnesInit OK, Dkc1SramLoad=%s", sram_ok ? "OK" : sram_err);
            ppu_pixels = (uint8_t *)malloc((size_t)DKC1_SNES_MAX_WIDTH * DKC1_SNES_HEIGHT * 4u);
            if (ppu_pixels) {
                vita_memory_note_ram_alloc((size_t)DKC1_SNES_MAX_WIDTH * DKC1_SNES_HEIGHT * 4u);
                running_full_game = true;
                vita_log_info("Full DKC1Recomp runtime initialized (%s, aspect=%s)",
                              vita_rom_region_name(rom_res.region),
                              vita_aspect_mode_name(aspect_mode));
            }
        } else {
            vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_CPU, "snes_init_failed",
                            "SnesInit rejected verified ROM; falling back to smoke bring-up");
        }
        vita_log_sync();
    }
#endif
#endif

    vita_memory_log_telemetry("post_boot");

    VitaSynthState synth;
    vita_synth_init(&synth);

    VitaFrameClock frame_clock;
    vita_clock_init(&frame_clock, vita_time_us());

    VitaGifRecorder gif_rec;
    memset(&gif_rec, 0, sizeof(gif_rec));
    uint32_t capture_counter = 0;
    uint32_t burst_id = 0;
    uint32_t burst_frame_idx = 0;

    /* Holds up to 641 stereo samples (50 Hz PAL frame @ 32040 Hz) or 534 (60 Hz NTSC) */
    int16_t snes_pcm_32040[700 * 2];
    uint64_t last_perf_log_us = vita_time_us();

    bool running = true;
    while (running) {
        uint64_t frame_start_us = vita_time_us();
        double dt_sec = 1.0 / VITA_TARGET_FPS;
        uint32_t steps = vita_clock_step(&frame_clock, frame_start_us, 2u, &dt_sec);

        /* Poll SceCtrl + SceTouch */
        VitaInputState input;
        vita_input_poll(&input);
        if (input.quit_requested) {
            running = false;
            break;
        }
        if (input.toggle_aspect_pressed) {
            aspect_mode = (aspect_mode == VITA_ASPECT_16_9) ? VITA_ASPECT_4_3 : VITA_ASPECT_16_9;
            vita_gxm_clear_pillarbox();
#if defined(DKC1_VITA_HAS_ENGINE) && DKC1_VITA_HAS_ENGINE
            Dkc1VideoSetWidescreen(aspect_mode == VITA_ASPECT_16_9);
            Dkc1VideoSetAspect(aspect_mode == VITA_ASPECT_16_9 ? kDkc1VideoAspect16x9 : kDkc1VideoAspectNative);
#endif
            vita_log_info("Switched aspect mode -> %s", vita_aspect_mode_name(aspect_mode));
        }
        if (input.cycle_scaling_pressed) {
            scaling_mode = (VitaScalingMode)((scaling_mode + 1) % VITA_SCALE_MODE_COUNT);
            vita_log_info("Switched scaling filter -> %s", vita_scaling_mode_name(scaling_mode));
        }
        if (input.toggle_pal_pacing_pressed) {
            vita_pal_cadence_init(&pal_cadence, !pal_cadence.enabled_50hz);
            vita_log_info("Switched game pacing -> %s (display locked 60 Hz)",
                          pal_cadence.enabled_50hz ? "50Hz PAL (5:6 cadence)" : "60Hz (1:1)");
        }
        if (input.run_bench_pressed) {
            (void)vita_bench_run_all(30u, &bench_report);
        }

        const uint32_t active_w = (aspect_mode == VITA_ASPECT_4_3)
                                      ? DKC1_SNES_WIDTH_4_3
                                      : DKC1_SNES_WIDTH_16_9;
        const uint32_t active_h = DKC1_SNES_HEIGHT;

        uint32_t tex_stride = 0;
        uint8_t *tex_pixels = vita_gxm_acquire_frame_buffer(&tex_stride);

        /* Step simulation / rendering */
        uint64_t sim_t0 = vita_time_us();
        if (running_full_game) {
#if defined(DKC1_VITA_HAS_ENGINE) && DKC1_VITA_HAS_ENGINE && defined(DKC1_VITA_HAS_GENERATED) && DKC1_VITA_HAS_GENERATED
            bool do_step = vita_pal_cadence_should_step(&pal_cadence);
            if (do_step) {
                uint32_t run_steps = pal_cadence.enabled_50hz ? 1u : steps;
                for (uint32_t s = 0; s < run_steps; ++s) {
                    (void)RtlRunFrame((uint32_t)input.snes_mask);
                    if (g_fail || !Dkc1LastLleResult()) {
                        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_CPU, "recomp_frame_fault",
                                        "g_fail=%d lle=%d", (int)g_fail, Dkc1LastLleResult());
                        running = false;
                        break;
                    }
                }
            }
            if (running && ppu_pixels && tex_pixels) {
                const uint32_t ppu_w = (uint32_t)Dkc1VideoWidth();
                const uint32_t ppu_stride = ppu_w * 4u;
                if (do_step || frame_clock.total_frames <= 1u) {
                    Dkc1BeginDrawing(ppu_pixels, ppu_stride);
                    Dkc1DrawPpuFrame();
                }

                ParallelBlitCtx bctx = {
                    .src_bgrx   = ppu_pixels,
                    .src_stride = ppu_stride,
                    .dst_bgrx   = tex_pixels,
                    .dst_stride = tex_stride,
                    .width      = ppu_w
                };
                vita_cpu_run_parallel_rows(active_h, ppu_row_pack_worker, &bctx);

                if (do_step) {
                    /* 50 Hz PAL: 641 frames/step * 5/6 = 32050 Hz -> exact 48000 Hz output.
                     * 60 Hz NTSC: 534 frames/step * 60 = 32040 Hz -> exact 48000 Hz output. */
                    const size_t snes_audio_frames = pal_cadence.enabled_50hz ? 641u : 534u;
                    uint64_t aud_t0 = vita_time_us();
                    RtlRenderAudio(snes_pcm_32040, (int)snes_audio_frames, 2);
                    uint64_t aud_t1 = vita_time_us();
                    vita_audio_submit_snes_frame(snes_pcm_32040, snes_audio_frames, DKC1_SNES_AUDIO_RATE,
                                                 (aud_t1 >= aud_t0) ? (aud_t1 - aud_t0) : 0u);

                    char sram_err[192];
                    (void)Dkc1SramFlush(&sram_store, g_sram, (size_t)g_sram_size, false, sram_err, sizeof(sram_err));
                }
            }
#endif
        } else {
            /* ROM-less bring-up workload: delta-time driven animation + parallel Core 1/2
             * scanline synthesis + 8-voice FIR DSP audio (<1 ms/frame) */
            (void)steps;
            vita_synth_tick(&synth, dt_sec);

            if (tex_pixels) {
                ParallelSynthCtx pctx = {
                    .synth        = &synth,
                    .dst_bgrx     = tex_pixels,
                    .width        = active_w,
                    .height       = active_h,
                    .stride_bytes = tex_stride
                };
                vita_cpu_run_parallel_rows(active_h, synth_row_worker, &pctx);
            }

            uint64_t aud_t0 = vita_time_us();
            vita_synth_generate_dsp_audio(&synth, snes_pcm_32040, 534u);
            uint64_t aud_t1 = vita_time_us();
            vita_audio_submit_snes_frame(snes_pcm_32040, 534u, DKC1_SNES_AUDIO_RATE,
                                         (aud_t1 >= aud_t0) ? (aud_t1 - aud_t0) : 0u);
        }
        uint64_t sim_t1 = vita_time_us();
        vita_cpu_record_busy_us(0, (sim_t1 >= sim_t0) ? (sim_t1 - sim_t0) : 0u);

        /* Handle static PNG/RAW and motion GIF89a/frame-burst captures */
        if (tex_pixels && input.capture_png_pressed) {
            vita_capture_ensure_dir(VITA_CAPTURE_DIR);
            char cpath[256];
            snprintf(cpath, sizeof(cpath), "%s/frame_%04u.png", VITA_CAPTURE_DIR, ++capture_counter);
            if (vita_capture_save_png_bgrx(cpath, tex_pixels, active_w, active_h, tex_stride)) {
                vita_log_info("Saved static PNG capture: %s (%ux%u)", cpath, active_w, active_h);
            }
        }
        if (tex_pixels && input.capture_raw_pressed) {
            vita_capture_ensure_dir(VITA_CAPTURE_DIR);
            char cpath[256];
            snprintf(cpath, sizeof(cpath), "%s/frame_%04u.raw", VITA_CAPTURE_DIR, ++capture_counter);
            if (vita_capture_save_raw_bgrx(cpath, tex_pixels, active_w, active_h, tex_stride)) {
                vita_log_info("Saved static RAW capture: %s (%ux%u BGRX)", cpath, active_w, active_h);
            }
        }
        if (input.toggle_gif_pressed) {
            if (!gif_rec.active) {
                vita_capture_ensure_dir(VITA_CAPTURE_DIR);
                char gpath[256];
                snprintf(gpath, sizeof(gpath), "%s/motion_%04u.gif", VITA_CAPTURE_DIR, ++burst_id);
                burst_frame_idx = 0;
                if (vita_gif_begin(&gif_rec, gpath, (uint16_t)active_w, (uint16_t)active_h)) {
                    vita_log_info("Started GIF89a + frame-burst capture: %s", gpath);
                }
            } else {
                uint32_t nf = gif_rec.frames_written;
                (void)vita_gif_finish(&gif_rec);
                vita_log_info("Finished GIF89a capture (%u frames)", nf);
            }
        }
        if (gif_rec.active && tex_pixels) {
            /* Record every 3rd frame (~20 FPS GIF, delay 5cs) + RAW burst up to 90 frames */
            if ((frame_clock.total_frames % 3u) == 0u) {
                (void)vita_gif_add_frame_bgrx(&gif_rec, tex_pixels, tex_stride, 5u);
                (void)vita_capture_save_burst_frame(VITA_CAPTURE_DIR, burst_id,
                                                    burst_frame_idx++, false,
                                                    tex_pixels, active_w, active_h, tex_stride);
                if (gif_rec.frames_written >= 90u) {
                    (void)vita_gif_finish(&gif_rec);
                    vita_log_info("Auto-completed 90-frame GIF89a capture");
                }
            }
        }

        /* Present via native single-scene TBDR sceGxm (locked to 59.94 Hz vblank) */
        vita_gxm_present_frame(aspect_mode, scaling_mode);
        if (frame_clock.total_frames == 1u) {
            vita_log_info("Boot complete: Frame 1 presented (%ux%u, full_game=%s)",
                          active_w, active_h, running_full_game ? "yes" : "smoke");
            vita_log_sync();
        } else if (frame_clock.total_frames == 60u) {
            VitaAudioStats ast;
            VitaGxmStats   gst;
            VitaClockInfo  live_clk;
            vita_audio_get_stats(&ast);
            vita_gxm_get_stats(&gst);
            vita_cpu_query_clocks(&live_clk);
            vita_log_tagged(VITA_LOG_PERF, VITA_BOTTLENECK_CPU, "frame60_milestone",
                            "fps=%.2f frame_ms=%.2f gxm_submit_us=%.1f audio_avg_us=%.1f audio_peak_us=%.1f ARM=%d MHz GPU=%d MHz aspect=%s filter=%s cadence=%s",
                            frame_clock.ewma_fps,
                            frame_clock.ewma_frame_ms,
                            gst.last_present_us,
                            ast.avg_frame_cost_us,
                            ast.peak_frame_cost_us,
                            live_clk.arm_mhz,
                            live_clk.gpu_mhz,
                            vita_aspect_mode_name(aspect_mode),
                            vita_scaling_mode_name(scaling_mode),
                            pal_cadence.enabled_50hz ? "50Hz_PAL_5:6" : "60Hz_1:1");
            vita_memory_log_telemetry("frame60");
            vita_log_sync();
        }

        /* Periodic telemetry */
        uint64_t now_us = vita_time_us();
        vita_cpu_sample_and_maybe_report(now_us);
        if (now_us >= last_perf_log_us + 2000000ULL) {
            last_perf_log_us = now_us;
            VitaAudioStats ast;
            VitaGxmStats   gst;
            VitaClockInfo  live_clk;
            vita_audio_get_stats(&ast);
            vita_gxm_get_stats(&gst);
            vita_cpu_query_clocks(&live_clk);
            vita_log_tagged(VITA_LOG_PERF, VITA_BOTTLENECK_CPU, "frame_pacing_summary",
                            "fps=%.2f frame_ms=%.2f gxm_submit_us=%.1f audio_avg_us=%.1f audio_peak_us=%.1f (budget<1000us) ARM=%d MHz GPU=%d MHz aspect=%s filter=%s cadence=%s",
                            frame_clock.ewma_fps,
                            frame_clock.ewma_frame_ms,
                            gst.last_present_us,
                            ast.avg_frame_cost_us,
                            ast.peak_frame_cost_us,
                            live_clk.arm_mhz,
                            live_clk.gpu_mhz,
                            vita_aspect_mode_name(aspect_mode),
                            vita_scaling_mode_name(scaling_mode),
                            pal_cadence.enabled_50hz ? "50Hz_PAL_5:6" : "60Hz_1:1");
        }

#ifndef __vita__
        /* Host dry-run safety: stop after 2 frames if ever compiled as host app */
        if (frame_clock.total_frames >= 2u) {
            running = false;
        }
#endif
    }

    if (gif_rec.active) {
        (void)vita_gif_finish(&gif_rec);
    }

#if defined(DKC1_VITA_HAS_ENGINE) && DKC1_VITA_HAS_ENGINE && defined(DKC1_VITA_HAS_GENERATED) && DKC1_VITA_HAS_GENERATED
    if (running_full_game) {
        char sram_err[192];
        (void)Dkc1SramFlush(&sram_store, g_sram, (size_t)g_sram_size, true, sram_err, sizeof(sram_err));
    }
    if (ppu_pixels) {
        free(ppu_pixels);
        vita_memory_note_ram_free((size_t)DKC1_SNES_MAX_WIDTH * DKC1_SNES_HEIGHT * 4u);
    }
#endif

    if (rom_data) {
        free(rom_data);
        vita_memory_note_ram_free(rom_size);
    }

    vita_memory_log_telemetry("shutdown");
    vita_audio_shutdown();
#if defined(DKC1_VITA_HAS_ENGINE) && DKC1_VITA_HAS_ENGINE
    vita_host_bridge_shutdown();
#endif
    vita_gxm_shutdown();
    vita_media_shutdown();
    vita_cpu_shutdown();
    vita_log_shutdown();

#ifdef __vita__
    sceKernelExitProcess(0);
#endif
    return 0;
}
