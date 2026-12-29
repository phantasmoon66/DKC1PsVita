#include "vita_viewport.h"

void vita_viewport_compute(VitaAspectMode aspect,
                           int display_w, int display_h,
                           int tex_w, int tex_h,
                           VitaViewportQuad *out) {
    if (!out) return;
    if (display_w <= 0) display_w = VITA_DISPLAY_WIDTH;
    if (display_h <= 0) display_h = VITA_DISPLAY_HEIGHT;
    if (tex_w <= 0) tex_w = VITA_SRC_TEX_WIDTH;
    if (tex_h <= 0) tex_h = VITA_SRC_TEX_HEIGHT;

    const int src_w = (aspect == VITA_ASPECT_4_3) ? DKC1_SNES_WIDTH_4_3 : DKC1_SNES_WIDTH_16_9;
    const int src_h = DKC1_SNES_HEIGHT;

    /* SNES 7:6 pixel aspect ratio:
     * - 256x224 * (7/6) = 4:3 (1.3333) -> pillarboxed to ~725x544 on 960x544
     * - 342x224 * (7/6) = 1.78125      -> fills 960x544 (1.7647) cleanly */
    const float target_aspect = (aspect == VITA_ASPECT_4_3)
                                    ? (4.0f / 3.0f)
                                    : ((float)display_w / (float)display_h);
    const float display_aspect = (float)display_w / (float)display_h;

    float dst_w = (float)display_w;
    float dst_h = (float)display_h;
    if (target_aspect < display_aspect) {
        dst_w = dst_h * target_aspect;
    } else if (target_aspect > display_aspect) {
        dst_h = dst_w / target_aspect;
    }

    const float half_w_ndc = dst_w / (float)display_w;
    const float half_h_ndc = dst_h / (float)display_h;

    out->ndc_x0       = -half_w_ndc;
    out->ndc_x1       =  half_w_ndc;
    /* In sceGxm NDC, +Y is top, -Y is bottom; UV v=0 is top of framebuffer. */
    out->ndc_y0       =  half_h_ndc;
    out->ndc_y1       = -half_h_ndc;

    out->uv_u0        = 0.0f;
    out->uv_v0        = 0.0f;
    out->uv_u1        = (float)src_w / (float)tex_w;
    out->uv_v1        = (float)src_h / (float)tex_h;

    out->src_width    = src_w;
    out->src_height   = src_h;
    out->dst_width_px = dst_w;
    out->dst_height_px = dst_h;
    out->scale_x      = dst_w / (float)src_w;
    out->scale_y      = dst_h / (float)src_h;
}

const char *vita_aspect_mode_name(VitaAspectMode aspect) {
    return (aspect == VITA_ASPECT_4_3) ? "4:3 (256x224)" : "16:9 (342x224)";
}

const char *vita_scaling_mode_name(VitaScalingMode mode) {
    switch (mode) {
        case VITA_SCALE_NEAREST:        return "Nearest";
        case VITA_SCALE_LINEAR:         return "Linear";
        case VITA_SCALE_SHARP_BILINEAR: return "Sharp Bilinear";
        default:                        return "Sharp Bilinear";
    }
}
