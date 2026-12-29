#ifndef DKC1_VITA_VIEWPORT_H
#define DKC1_VITA_VIEWPORT_H

#include "vita_platform.h"

typedef struct VitaViewportQuad {
    /* NDC rect [-1, 1] for aspect-fitted quad on 960x544 */
    float ndc_x0;
    float ndc_y0;
    float ndc_x1;
    float ndc_y1;
    /* Normalized UV sub-rect within VITA_SRC_TEX_WIDTH x VITA_SRC_TEX_HEIGHT */
    float uv_u0;
    float uv_v0;
    float uv_u1;
    float uv_v1;
    /* Active source dimensions and output pixel dimensions */
    int   src_width;
    int   src_height;
    float dst_width_px;
    float dst_height_px;
    float scale_x;
    float scale_y;
} VitaViewportQuad;

/* Compute exact aspect-fitted viewport quad for 16:9 (342x224) or 4:3 (256x224)
 * on the PS Vita display (960x544), using SNES 7:6 pixel aspect ratio. */
void vita_viewport_compute(VitaAspectMode aspect,
                           int display_w, int display_h,
                           int tex_w, int tex_h,
                           VitaViewportQuad *out);

const char *vita_aspect_mode_name(VitaAspectMode aspect);
const char *vita_scaling_mode_name(VitaScalingMode mode);

#endif /* DKC1_VITA_VIEWPORT_H */
