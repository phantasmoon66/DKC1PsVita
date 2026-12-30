#ifndef DKC1_VITA_PLATFORM_H
#define DKC1_VITA_PLATFORM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Display & SNES framebuffer dimensions */
#define VITA_DISPLAY_WIDTH          960
#define VITA_DISPLAY_HEIGHT         544
#define VITA_DISPLAY_STRIDE         960
#define VITA_DISPLAY_BUFFER_COUNT   3

#define DKC1_SNES_WIDTH_4_3         256
#define DKC1_SNES_WIDTH_16_9        342
#define DKC1_SNES_MAX_WIDTH         448
#define DKC1_SNES_HEIGHT            224

/* Pow2 linear texture container holding up to 448x224 BGRX8888 without reallocation */
#define VITA_SRC_TEX_WIDTH          512
#define VITA_SRC_TEX_HEIGHT         256
#define VITA_SRC_TEX_COUNT          3

/* Performance & hardware budget targets (stock clocks — never force overclock) */
#define VITA_TARGET_FPS             60.0
#define VITA_DISPLAY_REFRESH_HZ     59.94005994
#define VITA_FRAME_BUDGET_US        16667u   /* 60 FPS cap (1/60s = 16.667 ms) */
#define VITA_AUDIO_BUDGET_US        1000u    /* < 1 ms per frame hard budget */

#define VITA_STOCK_CPU_MHZ          333
#define VITA_STOCK_GPU_MHZ          166

#define VITA_RAM_BUDGET_BYTES       (381ULL * 1024ULL * 1024ULL) /* 381 MiB with DMR */
#define VITA_VMEM_BUDGET_BYTES      (112ULL * 1024ULL * 1024ULL) /* 112 MiB CDRAM */

/* Audio output contract (SCE_AUDIO_OUT_PORT_TYPE_MAIN mandates 48000 Hz) */
#define VITA_AUDIO_OUT_RATE         48000u
#define DKC1_SNES_AUDIO_RATE        32040u
#define VITA_AUDIO_GRAIN_SAMPLES    512u     /* multiple of 64; 10.67 ms @ 48 kHz */
#define VITA_AUDIO_CHANNELS         2u

/* Vita filesystem paths */
#define VITA_DATA_ROOT              "ux0:data/DKC1PsVita"
#define VITA_ROM_PATH               "ux0:data/DKC1PsVita/dkc1.sfc"
#define VITA_ROM_EU_FALLBACK_PATH   "ux0:data/DKC1PsVita/dkc1_eu.sfc"
#define VITA_SAVE_DIR               "ux0:data/DKC1PsVita/saves"
#define VITA_SAVE_PATH              "ux0:data/DKC1PsVita/saves/save.srm"
#define VITA_SHADER_CACHE_DIR       "ux0:data/DKC1PsVita/shaders"
#define VITA_CAPTURE_DIR            "ux0:data/DKC1PsVita/captures"
#define VITA_LOG_DIR                "ux0:data/DKC1PsVita/logs"
#define VITA_LOG_PATH               "ux0:data/DKC1PsVita/logs/dkc1_vita.log"
#define VITA_APP_SHADER_DIR         "app0:shaders"

typedef enum VitaScalingMode {
    VITA_SCALE_NEAREST        = 0,
    VITA_SCALE_LINEAR         = 1,
    VITA_SCALE_SHARP_BILINEAR = 2,
    VITA_SCALE_MODE_COUNT     = 3
} VitaScalingMode;

typedef enum VitaAspectMode {
    VITA_ASPECT_16_9 = 0,  /* 342x224 widescreen (DKC1Recomp 7:6 PAR -> 1.781) */
    VITA_ASPECT_4_3  = 1,  /* 256x224 native SNES 4:3 */
    VITA_ASPECT_MODE_COUNT = 2
} VitaAspectMode;

#endif /* DKC1_VITA_PLATFORM_H */
