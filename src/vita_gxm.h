#ifndef DKC1_VITA_GXM_H
#define DKC1_VITA_GXM_H

#include "vita_platform.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum VitaShaderBackend {
    VITA_SHADER_NONE = 0,
    VITA_SHADER_CACHED_GXP,
    VITA_SHADER_VITASHARK,
    VITA_SHADER_EMBEDDED_FALLBACK
} VitaShaderBackend;

typedef struct VitaGxmStats {
    bool              initialized;
    VitaShaderBackend shader_backend;
    VitaScalingMode   scaling_mode;
    VitaAspectMode    aspect_mode;
    bool              sharp_bilinear_available;
    double            last_present_us;
    uint64_t          frames_presented;
} VitaGxmStats;

/* Initialize native sceGxm single-scene TBDR pipeline:
 * - Triple-buffered 960x544 CDRAM display surfaces (6.75 MiB VMEM)
 * - Triple-buffered 512x256 linear BGRX source textures (1.5 MiB VMEM)
 * - No depth/stencil buffer, zero mid-scene tile flushes
 * - 2-tier shader loader: app0/ux0 .gxp cache -> vitaShaRK Cg->GXP -> optional LGPL-3.0 fallback. */
bool vita_gxm_init(void);
void vita_gxm_shutdown(void);

/* Acquire writable BGRX8888 pointer for the next source texture ring slot
 * (stride = VITA_SRC_TEX_WIDTH * 4 = 2048 bytes). Zero GPU/CPU race. */
uint8_t *vita_gxm_acquire_frame_buffer(uint32_t *out_stride_bytes);

/* Present the acquired source texture in a single TBDR scene and queue vblank swap. */
void vita_gxm_present_frame(VitaAspectMode aspect, VitaScalingMode scaling);

/* Clear display surfaces to black when toggling 16:9 <-> 4:3 pillarbox mode. */
void vita_gxm_clear_pillarbox(void);

void vita_gxm_get_stats(VitaGxmStats *out_stats);

#endif /* DKC1_VITA_GXM_H */
