#include "vita_gxm.h"
#include "vita_gxm_fallback_shaders.h"
#include "vita_log.h"
#include "vita_memory.h"
#include "vita_timing.h"
#include "vita_viewport.h"

#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __vita__
#include <psp2/display.h>
#include <psp2/gxm.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#ifdef VITA_USE_SHARK
#include <vitashark.h>
#endif

/* Embedded Cg sources matching shaders/dkc1_present_{v,f}.cg so vitaShaRK can
 * compile & cache .gxp even if app0:shaders Cg files are absent.
 *
 * Precision rationale (SGX543MP4+ @ stock 166 MHz):
 * - highp (FP32) vertex POSITION/TEXCOORD0 and fragment Sharp Bilinear UV math
 *   (342.0 texel scale overflows lowp and quantizes in mediump/FP16).
 * - mediump (half2) for scale factors (1.0..4.0).
 * - lowp (fixed4) for SNES 8-bit UNORM sampled color output (lossless, saves USSE regs).
 * - Toksvig normal-map specular AA is intentionally NOT implemented: 2D SNES
 *   framebuffer presentation has no normal maps or specular BRDF. */
static const char kPresentVertCg[] =
    "void main(\n"
    "    float2 aPosition : POSITION,\n"
    "    float2 aTexcoord : TEXCOORD0,\n"
    "    uniform float4 uViewportRect,\n"
    "    uniform float4 uUvRect,\n"
    "    float4 out vPosition : POSITION,\n"
    "    float2 out vTexcoord : TEXCOORD0)\n"
    "{\n"
    "    float2 ndc = float2(\n"
    "        lerp(uViewportRect.x, uViewportRect.z, aPosition.x),\n"
    "        lerp(uViewportRect.y, uViewportRect.w, aPosition.y)\n"
    "    );\n"
    "    float2 uv = float2(\n"
    "        lerp(uUvRect.x, uUvRect.z, aTexcoord.x),\n"
    "        lerp(uUvRect.y, uUvRect.w, aTexcoord.y)\n"
    "    );\n"
    "    vPosition = float4(ndc, 0.0f, 1.0f);\n"
    "    vTexcoord = uv;\n"
    "}\n";

static const char kPresentFragCg[] =
    "fixed4 main(\n"
    "    float2 vTexcoord : TEXCOORD0,\n"
    "    uniform sampler2D uTex : TEXUNIT0,\n"
    "    uniform float4 uTexParams,\n"
    "    uniform float4 uModeParams\n"
    ") : COLOR\n"
    "{\n"
    "    float2 sampleUv = vTexcoord;\n"
    "    if (uModeParams.x > 1.5f) {\n"
    "        float2 texSize  = uTexParams.xy;\n"
    "        half2  scale    = max(half2(uTexParams.zw), half2(1.0, 1.0));\n"
    "        float2 texel    = vTexcoord * texSize - 0.5f;\n"
    "        float2 base     = floor(texel);\n"
    "        float2 f        = texel - base;\n"
    "        float2 halfBand = float2(0.5f, 0.5f) - float2(0.5f, 0.5f) / float2(scale);\n"
    "        float2 adjusted = saturate((f - halfBand) * float2(scale));\n"
    "        sampleUv = (base + adjusted + 0.5f) / texSize;\n"
    "    }\n"
    "    fixed4 color = fixed4(tex2D(uTex, sampleUv));\n"
    "    return fixed4(color.rgb, 1.0);\n"
    "}\n";

typedef struct GxmQuadVertex {
    float x, y;
    float u, v;
} GxmQuadVertex;

typedef struct GxmDisplayData {
    void *address;
} GxmDisplayData;

typedef struct VitaGxmState {
    SceGxmContext        *context;
    SceGxmRenderTarget   *render_target;
    SceGxmShaderPatcher  *shader_patcher;

    void                 *ctx_host_mem;
    VitaMemBlock          vdm_ring;
    VitaMemBlock          vert_ring;
    VitaMemBlock          frag_ring;
    VitaMemBlock          frag_usse_ring;

    VitaMemBlock          patcher_buf;
    VitaMemBlock          patcher_vert_usse;
    VitaMemBlock          patcher_frag_usse;

    VitaMemBlock          display_mem[VITA_DISPLAY_BUFFER_COUNT];
    SceGxmColorSurface    display_surf[VITA_DISPLAY_BUFFER_COUNT];
    SceGxmSyncObject     *display_sync[VITA_DISPLAY_BUFFER_COUNT];
    int                   back_buf_idx;
    int                   front_buf_idx;

    VitaMemBlock          src_tex_mem[VITA_SRC_TEX_COUNT];
    SceGxmTexture         src_tex[VITA_SRC_TEX_COUNT];
    int                   src_tex_idx;

    VitaMemBlock          quad_vb_mem;
    VitaMemBlock          quad_ib_mem;

    SceGxmProgram        *vert_gxp_owned;
    SceGxmProgram        *frag_gxp_owned;
    SceGxmShaderPatcherId vert_id;
    SceGxmShaderPatcherId frag_id;
    SceGxmVertexProgram  *vert_prog;
    SceGxmFragmentProgram *frag_prog;

    /* Uniform handles (primary Cg shader) */
    const SceGxmProgramParameter *u_viewport_rect;
    const SceGxmProgramParameter *u_uv_rect;
    const SceGxmProgramParameter *u_tex_params;
    const SceGxmProgramParameter *u_mode_params;

    /* Uniform handles (optional LGPL-3.0 embedded blit fallback) */
    const SceGxmProgramParameter *u_fb_position;
    const SceGxmProgramParameter *u_fb_texcoord;

    bool                  shark_initialized;
    bool                  using_fallback_shader;
    bool                  warned_sharp_fallback;
    VitaGxmStats          stats;
} VitaGxmState;

static VitaGxmState g_gxm;

static uint32_t fnv1a_32(const char *str) {
    uint32_t h = 2166136261u;
    for (const unsigned char *p = (const unsigned char *)str; *p; ++p) {
        h ^= (uint32_t)*p;
        h *= 16777619u;
    }
    return h;
}

static void gxm_display_callback(const void *callback_data) {
    const GxmDisplayData *dd = (const GxmDisplayData *)callback_data;
    SceDisplayFrameBuf fb;
    memset(&fb, 0, sizeof(fb));
    fb.size        = sizeof(fb);
    fb.base        = dd->address;
    fb.pitch       = VITA_DISPLAY_STRIDE;
    fb.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
    fb.width       = VITA_DISPLAY_WIDTH;
    fb.height      = VITA_DISPLAY_HEIGHT;
    sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
    /* Lock display queue pacing to every vblank (59.94 Hz / 60 FPS cap) */
    sceDisplayWaitVblankStart();
}

static void *patcher_host_alloc(void *user_data, SceSize size) {
    (void)user_data;
    return malloc(size);
}

static void patcher_host_free(void *user_data, void *mem) {
    (void)user_data;
    free(mem);
}

static SceGxmProgram *load_gxp_file(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); return NULL; }
    long sz = ftell(fp);
    if (sz <= 0 || sz > 2 * 1024 * 1024 || fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return NULL;
    }
    void *buf = memalign(16, (size_t)sz);
    if (!buf) { fclose(fp); return NULL; }
    if (fread(buf, 1, (size_t)sz, fp) != (size_t)sz) {
        free(buf);
        fclose(fp);
        return NULL;
    }
    fclose(fp);

    SceGxmProgram *prog = (SceGxmProgram *)buf;
    if (sceGxmProgramCheck(prog) != 0) {
        free(buf);
        return NULL;
    }
    return prog;
}

static void save_gxp_cache(const char *path, const void *data, uint32_t size) {
    sceIoMkdir(VITA_DATA_ROOT, 0777);
    sceIoMkdir(VITA_SHADER_CACHE_DIR, 0777);
    FILE *fp = fopen(path, "wb");
    if (!fp) return;
    (void)fwrite(data, 1, size, fp);
    fclose(fp);
}

#ifdef VITA_USE_SHARK
static void shark_log_cb(const char *msg, shark_log_level level, int line) {
    VitaLogLevel lv = (level == SHARK_LOG_ERROR) ? VITA_LOG_ERROR
                    : (level == SHARK_LOG_WARNING) ? VITA_LOG_WARN
                    : VITA_LOG_PERF;
    vita_log_tagged(lv, VITA_BOTTLENECK_GPU, "vitashark_compiler",
                    "line=%d %s", line, msg ? msg : "");
}

static bool try_init_shark(void) {
    shark_install_log_cb(shark_log_cb);
    shark_set_warnings_level(SHARK_WARN_LOW);
    static const char *const kPaths[] = {
        "ur0:data/libshacccg.suprx",
        "ur0:data/external/libshacccg.suprx",
        NULL
    };
    /* Prefer shark_init_simple() first: our pure Sony Cg shaders do not require
     * SceShaccCgExt taihen hooks, avoiding version-sensitive offset patches. */
    for (size_t i = 0; i < 3; ++i) {
        int rc = shark_init_simple(kPaths[i]);
        if (rc >= 0) {
            g_gxm.shark_initialized = true;
            vita_log_info("vitaShaRK initialized via shark_init_simple(%s)",
                          kPaths[i] ? kPaths[i] : "NULL");
            return true;
        }
    }
    for (size_t i = 0; i < 3; ++i) {
        int rc = shark_init(kPaths[i]);
        if (rc >= 0) {
            g_gxm.shark_initialized = true;
            vita_log_info("vitaShaRK initialized via shark_init(%s)",
                          kPaths[i] ? kPaths[i] : "NULL");
            return true;
        }
    }
    vita_log_tagged(VITA_LOG_WARN, VITA_BOTTLENECK_GPU, "vitashark_init_unavailable",
                    "libshacccg.suprx could not be initialized via simple or extended init");
    return false;
}

static SceGxmProgram *compile_with_shark_and_cache(const char *cg_src,
                                                   shark_type stype,
                                                   const char *cache_path) {
    if (!cg_src || !*cg_src) return NULL;
    /* vitashark.c treats *size as IN/OUT: caller MUST initialize *size to strlen(cg_src). */
    uint32_t size = (uint32_t)strlen(cg_src);
    const char *kind = (stype == SHARK_VERTEX_SHADER) ? "vertex" : "fragment";
    vita_log_info("vitaShaRK compiling %s shader (input_size=%u bytes)...", kind, (unsigned)size);

    /* Safe default flags (matches vkvita): avoids aggressive fastmath/fastprecision bugs. */
    SceGxmProgram *tmp = shark_compile_shader_extended(
        cg_src, &size, stype, SHARK_OPT_DEFAULT,
        SHARK_DISABLE, SHARK_DISABLE, SHARK_DISABLE);
    if (!tmp || size == 0) {
        vita_log_tagged(VITA_LOG_WARN, VITA_BOTTLENECK_GPU, "vitashark_compile_failed",
                        "%s shader compile returned tmp=%p out_size=%u",
                        kind, (const void *)tmp, (unsigned)size);
        shark_clear_output();
        return NULL;
    }

    vita_log_info("vitaShaRK compiled %s shader cleanly (gxp_size=%u bytes)", kind, (unsigned)size);
    void *copy = memalign(16, size);
    if (copy) {
        memcpy(copy, tmp, size);
        save_gxp_cache(cache_path, copy, size);
    }
    shark_clear_output();
    if (!copy) return NULL;
    if (sceGxmProgramCheck((const SceGxmProgram *)copy) != 0) {
        vita_log_tagged(VITA_LOG_WARN, VITA_BOTTLENECK_GPU, "vitashark_gxp_check_failed",
                        "%s compiled GXP failed sceGxmProgramCheck", kind);
        free(copy);
        return NULL;
    }
    return (SceGxmProgram *)copy;
}
#endif

static bool load_or_compile_shaders(void) {
    const uint32_t v_hash = fnv1a_32(kPresentVertCg);
    const uint32_t f_hash = fnv1a_32(kPresentFragCg);

    char app_v[128], app_f[128], cache_v[128], cache_f[128];
    snprintf(app_v,   sizeof(app_v),   "%s/%08x_v.gxp", VITA_APP_SHADER_DIR, v_hash);
    snprintf(app_f,   sizeof(app_f),   "%s/%08x_f.gxp", VITA_APP_SHADER_DIR, f_hash);
    snprintf(cache_v, sizeof(cache_v), "%s/%08x_v.gxp", VITA_SHADER_CACHE_DIR, v_hash);
    snprintf(cache_f, sizeof(cache_f), "%s/%08x_f.gxp", VITA_SHADER_CACHE_DIR, f_hash);

    vita_log_info("GXM shaders: checking cache (%08x_v.gxp, %08x_f.gxp)...", v_hash, f_hash);

    /* Tier 1a: Check pre-packaged app0:shaders/ or cached ux0:data/DKC1PsVita/shaders/ */
    g_gxm.vert_gxp_owned = load_gxp_file(app_v);
    if (!g_gxm.vert_gxp_owned) g_gxm.vert_gxp_owned = load_gxp_file(cache_v);
    g_gxm.frag_gxp_owned = load_gxp_file(app_f);
    if (!g_gxm.frag_gxp_owned) g_gxm.frag_gxp_owned = load_gxp_file(cache_f);

    if (g_gxm.vert_gxp_owned && g_gxm.frag_gxp_owned) {
        g_gxm.stats.shader_backend = VITA_SHADER_CACHED_GXP;
        g_gxm.stats.sharp_bilinear_available = true;
        vita_log_tagged(VITA_LOG_PERF, VITA_BOTTLENECK_GPU, "shader_cache_hit",
                        "loaded cached GXP shaders (%08x_v.gxp, %08x_f.gxp); zero runtime compile cost",
                        v_hash, f_hash);
        return true;
    }

    /* Tier 1b: Runtime Cg -> GXP compile via vitaShaRK + save to persistent disk cache.
     * Note: shark_end() is intentionally deferred to vita_gxm_shutdown() (matching vitaGL)
     * so we never unload libshacccg mid-boot immediately after compilation. */
#ifdef VITA_USE_SHARK
    if (try_init_shark()) {
        if (!g_gxm.vert_gxp_owned) {
            g_gxm.vert_gxp_owned = compile_with_shark_and_cache(kPresentVertCg, SHARK_VERTEX_SHADER, cache_v);
        }
        if (!g_gxm.frag_gxp_owned) {
            g_gxm.frag_gxp_owned = compile_with_shark_and_cache(kPresentFragCg, SHARK_FRAGMENT_SHADER, cache_f);
        }
    }
    if (g_gxm.vert_gxp_owned && g_gxm.frag_gxp_owned) {
        g_gxm.stats.shader_backend = VITA_SHADER_VITASHARK;
        g_gxm.stats.sharp_bilinear_available = true;
        vita_log_tagged(VITA_LOG_PERF, VITA_BOTTLENECK_GPU, "shader_vitashark_compiled",
                        "compiled & cached Cg->GXP shaders via vitaShaRK (Sharp Bilinear + Linear + Nearest ready)");
        return true;
    }
#endif

    free(g_gxm.vert_gxp_owned); g_gxm.vert_gxp_owned = NULL;
    free(g_gxm.frag_gxp_owned); g_gxm.frag_gxp_owned = NULL;

    /* Tier 2: Optional embedded LGPL-3.0 precompiled blit fallback (Nearest + Linear) */
#ifdef VITA_EMBED_FALLBACK_SHADERS
    g_gxm.using_fallback_shader = true;
    g_gxm.stats.shader_backend = VITA_SHADER_EMBEDDED_FALLBACK;
    g_gxm.stats.sharp_bilinear_available = false;
    vita_log_tagged(VITA_LOG_WARN, VITA_BOTTLENECK_GPU, "shader_fallback_blit_active",
                    "libshacccg.suprx and cached .gxp unavailable; using LGPL-3.0 embedded blit fallback (Nearest/Linear active, Sharp Bilinear degrades to Linear)");
    return true;
#else
    vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_GPU, "shader_load_failed",
                    "no cached .gxp, vitaShaRK unavailable, and embedded fallback disabled");
    return false;
#endif
}

bool vita_gxm_init(void) {
    memset(&g_gxm, 0, sizeof(g_gxm));
    g_gxm.stats.scaling_mode = VITA_SCALE_SHARP_BILINEAR;
    g_gxm.stats.aspect_mode  = VITA_ASPECT_16_9;

    vita_log_info("GXM init: starting native sceGxm TBDR setup...");

    SceGxmInitializeParams init_params;
    memset(&init_params, 0, sizeof(init_params));
    init_params.flags                        = 0;
    init_params.displayQueueMaxPendingCount  = VITA_DISPLAY_BUFFER_COUNT - 1;
    init_params.displayQueueCallback         = gxm_display_callback;
    init_params.displayQueueCallbackDataSize = sizeof(GxmDisplayData);
    /* 4 MiB parameter buffer is ample for single-scene 2D quad (saves 12 MiB vs 16 MiB default) */
    init_params.parameterBufferSize          = 4u * 1024u * 1024u;

    int rc = sceGxmInitialize(&init_params);
    if (rc < 0) {
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_GPU, "gxm_init_failed", "rc=0x%08X", (unsigned)rc);
        return false;
    }

    g_gxm.ctx_host_mem = malloc(SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE);
    /* Allocate non-CDRAM GPU rings uncached (USER_RW_UNCACHE) to prevent stale D-cache lines. */
    if (!g_gxm.ctx_host_mem ||
        !vita_gpu_lpddr_alloc(SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE, true, false, "gxm_vdm", &g_gxm.vdm_ring) ||
        !vita_gpu_lpddr_alloc(SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE, true, false, "gxm_vtx", &g_gxm.vert_ring) ||
        !vita_gpu_lpddr_alloc(SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE, true, false, "gxm_frg", &g_gxm.frag_ring) ||
        !vita_usse_alloc(SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE, true, "gxm_fusse", &g_gxm.frag_usse_ring)) {
        vita_gxm_shutdown();
        return false;
    }

    SceGxmContextParams ctx_params;
    memset(&ctx_params, 0, sizeof(ctx_params));
    ctx_params.hostMem                       = g_gxm.ctx_host_mem;
    ctx_params.hostMemSize                   = SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE;
    ctx_params.vdmRingBufferMem              = g_gxm.vdm_ring.base;
    ctx_params.vdmRingBufferMemSize          = g_gxm.vdm_ring.size;
    ctx_params.vertexRingBufferMem           = g_gxm.vert_ring.base;
    ctx_params.vertexRingBufferMemSize       = g_gxm.vert_ring.size;
    ctx_params.fragmentRingBufferMem         = g_gxm.frag_ring.base;
    ctx_params.fragmentRingBufferMemSize     = g_gxm.frag_ring.size;
    ctx_params.fragmentUsseRingBufferMem     = g_gxm.frag_usse_ring.base;
    ctx_params.fragmentUsseRingBufferMemSize = g_gxm.frag_usse_ring.size;
    ctx_params.fragmentUsseRingBufferOffset  = g_gxm.frag_usse_ring.usse_offset;

    rc = sceGxmCreateContext(&ctx_params, &g_gxm.context);
    if (rc < 0) {
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_GPU, "gxm_create_context_failed", "rc=0x%08X", (unsigned)rc);
        vita_gxm_shutdown();
        return false;
    }

    /* Single-scene TBDR render target (no MSAA, no depth/stencil, zero mid-scene flushes) */
    SceGxmRenderTargetParams rt_params;
    memset(&rt_params, 0, sizeof(rt_params));
    rt_params.flags                = 0;
    rt_params.width                = VITA_DISPLAY_WIDTH;
    rt_params.height               = VITA_DISPLAY_HEIGHT;
    rt_params.scenesPerFrame       = 1;
    rt_params.multisampleMode      = SCE_GXM_MULTISAMPLE_NONE;
    rt_params.multisampleLocations = 0;
    rt_params.driverMemBlock       = (SceUID)-1;

    rc = sceGxmCreateRenderTarget(&rt_params, &g_gxm.render_target);
    if (rc < 0) {
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_GPU, "gxm_create_rt_failed", "rc=0x%08X", (unsigned)rc);
        vita_gxm_shutdown();
        return false;
    }

    /* Triple-buffered 960x544 display surfaces in 256 KiB-aligned CDRAM (~6.75 MiB VMEM) */
    const uint32_t fb_bytes = VITA_DISPLAY_STRIDE * VITA_DISPLAY_HEIGHT * 4u;
    for (int i = 0; i < VITA_DISPLAY_BUFFER_COUNT; ++i) {
        if (!vita_vmem_alloc(fb_bytes, "gxm_disp_fb", &g_gxm.display_mem[i])) {
            vita_gxm_shutdown();
            return false;
        }
        memset(g_gxm.display_mem[i].base, 0, fb_bytes);
        rc = sceGxmColorSurfaceInit(&g_gxm.display_surf[i],
                                    SCE_GXM_COLOR_FORMAT_A8B8G8R8,
                                    SCE_GXM_COLOR_SURFACE_LINEAR,
                                    SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                    SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,
                                    VITA_DISPLAY_WIDTH,
                                    VITA_DISPLAY_HEIGHT,
                                    VITA_DISPLAY_STRIDE,
                                    g_gxm.display_mem[i].base);
        if (rc < 0 || sceGxmSyncObjectCreate(&g_gxm.display_sync[i]) < 0) {
            vita_gxm_shutdown();
            return false;
        }
    }
    g_gxm.back_buf_idx  = 0;
    g_gxm.front_buf_idx = VITA_DISPLAY_BUFFER_COUNT - 1;

    /* Triple-buffered 512x256 linear BGRX source textures in CDRAM (1.5 MiB VMEM)
     * Uses SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1RGB matching DKC1Recomp PPU [B,G,R,X] directly! */
    const uint32_t tex_bytes = VITA_SRC_TEX_WIDTH * VITA_SRC_TEX_HEIGHT * 4u;
    for (int i = 0; i < VITA_SRC_TEX_COUNT; ++i) {
        if (!vita_vmem_alloc(tex_bytes, "gxm_src_tex", &g_gxm.src_tex_mem[i])) {
            vita_gxm_shutdown();
            return false;
        }
        memset(g_gxm.src_tex_mem[i].base, 0, tex_bytes);
        rc = sceGxmTextureInitLinear(&g_gxm.src_tex[i],
                                     g_gxm.src_tex_mem[i].base,
                                     SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1RGB,
                                     VITA_SRC_TEX_WIDTH,
                                     VITA_SRC_TEX_HEIGHT,
                                     0);
        if (rc < 0) {
            vita_gxm_shutdown();
            return false;
        }
        sceGxmTextureSetUAddrMode(&g_gxm.src_tex[i], SCE_GXM_TEXTURE_ADDR_CLAMP);
        sceGxmTextureSetVAddrMode(&g_gxm.src_tex[i], SCE_GXM_TEXTURE_ADDR_CLAMP);
    }

    /* Shader patcher (uncached LPDDR buffer to avoid stale D-cache lines on GPU) */
    if (!vita_gpu_lpddr_alloc(64u * 1024u, true,  true,  "gxm_sp_buf",   &g_gxm.patcher_buf) ||
        !vita_usse_alloc(64u * 1024u,      false,        "gxm_sp_vusse", &g_gxm.patcher_vert_usse) ||
        !vita_usse_alloc(64u * 1024u,      true,         "gxm_sp_fusse", &g_gxm.patcher_frag_usse)) {
        vita_gxm_shutdown();
        return false;
    }

    SceGxmShaderPatcherParams sp_params;
    memset(&sp_params, 0, sizeof(sp_params));
    sp_params.hostAllocCallback    = patcher_host_alloc;
    sp_params.hostFreeCallback     = patcher_host_free;
    sp_params.bufferMem            = g_gxm.patcher_buf.base;
    sp_params.bufferMemSize        = g_gxm.patcher_buf.size;
    sp_params.vertexUsseMem        = g_gxm.patcher_vert_usse.base;
    sp_params.vertexUsseMemSize    = g_gxm.patcher_vert_usse.size;
    sp_params.vertexUsseOffset     = g_gxm.patcher_vert_usse.usse_offset;
    sp_params.fragmentUsseMem      = g_gxm.patcher_frag_usse.base;
    sp_params.fragmentUsseMemSize  = g_gxm.patcher_frag_usse.size;
    sp_params.fragmentUsseOffset   = g_gxm.patcher_frag_usse.usse_offset;

    rc = sceGxmShaderPatcherCreate(&sp_params, &g_gxm.shader_patcher);
    if (rc < 0) {
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_GPU, "gxm_shader_patcher_failed", "rc=0x%08X", (unsigned)rc);
        vita_gxm_shutdown();
        return false;
    }

    /* Static quad vertex/index buffers (uncached LPDDR so GPU reads exact bytes immediately) */
    if (!vita_gpu_lpddr_alloc(4096u, true, false, "gxm_quad_vb", &g_gxm.quad_vb_mem) ||
        !vita_gpu_lpddr_alloc(4096u, true, false, "gxm_quad_ib", &g_gxm.quad_ib_mem)) {
        vita_gxm_shutdown();
        return false;
    }
    GxmQuadVertex *verts = (GxmQuadVertex *)g_gxm.quad_vb_mem.base;
    verts[0] = (GxmQuadVertex){ 0.0f, 0.0f, 0.0f, 0.0f }; /* top-left */
    verts[1] = (GxmQuadVertex){ 1.0f, 0.0f, 1.0f, 0.0f }; /* top-right */
    verts[2] = (GxmQuadVertex){ 1.0f, 1.0f, 1.0f, 1.0f }; /* bottom-right */
    verts[3] = (GxmQuadVertex){ 0.0f, 1.0f, 0.0f, 1.0f }; /* bottom-left */

    uint16_t *indices = (uint16_t *)g_gxm.quad_ib_mem.base;
    indices[0] = 0; indices[1] = 1; indices[2] = 2; indices[3] = 3;

    vita_log_info("GXM init: loading/compiling presentation shaders...");
    if (!load_or_compile_shaders()) {
        vita_gxm_shutdown();
        return false;
    }

    const SceGxmProgram *v_prog = g_gxm.vert_gxp_owned;
    const SceGxmProgram *f_prog = g_gxm.frag_gxp_owned;
#ifdef VITA_EMBED_FALLBACK_SHADERS
    if (g_gxm.using_fallback_shader) {
        v_prog = (const SceGxmProgram *)kFallbackBlitVertGxp;
        f_prog = (const SceGxmProgram *)kFallbackBlitFragGxp;
    }
#endif

    vita_log_info("GXM init: registering %s shader programs...",
                  g_gxm.using_fallback_shader ? "fallback-blit" : "primary-cg");
    if (sceGxmShaderPatcherRegisterProgram(g_gxm.shader_patcher, v_prog, &g_gxm.vert_id) < 0 ||
        sceGxmShaderPatcherRegisterProgram(g_gxm.shader_patcher, f_prog, &g_gxm.frag_id) < 0) {
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_GPU, "gxm_register_program_failed", "shader register failed");
        vita_gxm_shutdown();
        return false;
    }

    if (!g_gxm.using_fallback_shader) {
        const SceGxmProgramParameter *attr_pos = sceGxmProgramFindParameterByName(v_prog, "aPosition");
        const SceGxmProgramParameter *attr_uv  = sceGxmProgramFindParameterByName(v_prog, "aTexcoord");
        if (!attr_pos || !attr_uv) {
            vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_GPU, "gxm_missing_vertex_attr",
                            "vertex shader missing required attribute(s): aPosition=%p aTexcoord=%p",
                            (const void *)attr_pos, (const void *)attr_uv);
            vita_gxm_shutdown();
            return false;
        }
        SceGxmVertexAttribute attrs[2];
        memset(attrs, 0, sizeof(attrs));
        attrs[0].streamIndex    = 0;
        attrs[0].offset         = 0;
        attrs[0].format         = SCE_GXM_ATTRIBUTE_FORMAT_F32;
        attrs[0].componentCount = 2;
        attrs[0].regIndex       = sceGxmProgramParameterGetResourceIndex(attr_pos);

        attrs[1].streamIndex    = 0;
        attrs[1].offset         = 8;
        attrs[1].format         = SCE_GXM_ATTRIBUTE_FORMAT_F32;
        attrs[1].componentCount = 2;
        attrs[1].regIndex       = sceGxmProgramParameterGetResourceIndex(attr_uv);

        SceGxmVertexStream stream;
        stream.stride      = sizeof(GxmQuadVertex);
        stream.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;

        rc = sceGxmShaderPatcherCreateVertexProgram(g_gxm.shader_patcher, g_gxm.vert_id,
                                                    attrs, 2, &stream, 1, &g_gxm.vert_prog);
        g_gxm.u_viewport_rect = sceGxmProgramFindParameterByName(v_prog, "uViewportRect");
        g_gxm.u_uv_rect       = sceGxmProgramFindParameterByName(v_prog, "uUvRect");
        g_gxm.u_tex_params    = sceGxmProgramFindParameterByName(f_prog, "uTexParams");
        g_gxm.u_mode_params   = sceGxmProgramFindParameterByName(f_prog, "uModeParams");
    } else {
        /* Embedded blit fallback uses INDEX semantic only (no vertex streams) */
        rc = sceGxmShaderPatcherCreateVertexProgram(g_gxm.shader_patcher, g_gxm.vert_id,
                                                    NULL, 0, NULL, 0, &g_gxm.vert_prog);
        g_gxm.u_fb_position = sceGxmProgramFindParameterByName(v_prog, "position");
        g_gxm.u_fb_texcoord = sceGxmProgramFindParameterByName(v_prog, "texcoord");
    }

    if (rc < 0) {
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_GPU, "gxm_create_vprog_failed", "rc=0x%08X", (unsigned)rc);
        vita_gxm_shutdown();
        return false;
    }

    /* Opaque blendInfo=NULL for single-scene fullscreen blit (minimum TBDR bandwidth) */
    rc = sceGxmShaderPatcherCreateFragmentProgram(g_gxm.shader_patcher, g_gxm.frag_id,
                                                  SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                                  SCE_GXM_MULTISAMPLE_NONE,
                                                  NULL,
                                                  v_prog,
                                                  &g_gxm.frag_prog);
    if (rc < 0) {
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_GPU, "gxm_create_fprog_failed", "rc=0x%08X", (unsigned)rc);
        vita_gxm_shutdown();
        return false;
    }

    g_gxm.stats.initialized = true;
    vita_log_tagged(VITA_LOG_PERF, VITA_BOTTLENECK_GPU, "gxm_tbdr_pipeline_ready",
                    "native sceGxm 960x544 triple-buffered CDRAM single-scene TBDR ready (backend=%d, no depth, no mid-scene flushes, no vkvita)",
                    (int)g_gxm.stats.shader_backend);
    return true;
}

void vita_gxm_shutdown(void) {
    if (g_gxm.context) {
        sceGxmFinish(g_gxm.context);
        sceGxmDisplayQueueFinish();
    }
    if (g_gxm.shader_patcher) {
        if (g_gxm.vert_prog) sceGxmShaderPatcherReleaseVertexProgram(g_gxm.shader_patcher, g_gxm.vert_prog);
        if (g_gxm.frag_prog) sceGxmShaderPatcherReleaseFragmentProgram(g_gxm.shader_patcher, g_gxm.frag_prog);
        if (g_gxm.vert_id)   sceGxmShaderPatcherUnregisterProgram(g_gxm.shader_patcher, g_gxm.vert_id);
        if (g_gxm.frag_id)   sceGxmShaderPatcherUnregisterProgram(g_gxm.shader_patcher, g_gxm.frag_id);
        sceGxmShaderPatcherDestroy(g_gxm.shader_patcher);
        g_gxm.shader_patcher = NULL;
    }
    free(g_gxm.vert_gxp_owned); g_gxm.vert_gxp_owned = NULL;
    free(g_gxm.frag_gxp_owned); g_gxm.frag_gxp_owned = NULL;

#ifdef VITA_USE_SHARK
    if (g_gxm.shark_initialized) {
        shark_end();
        g_gxm.shark_initialized = false;
    }
#endif

    vita_gpu_lpddr_free(&g_gxm.quad_ib_mem);
    vita_gpu_lpddr_free(&g_gxm.quad_vb_mem);
    vita_usse_free(&g_gxm.patcher_frag_usse);
    vita_usse_free(&g_gxm.patcher_vert_usse);
    vita_gpu_lpddr_free(&g_gxm.patcher_buf);

    for (int i = 0; i < VITA_SRC_TEX_COUNT; ++i) {
        vita_vmem_free(&g_gxm.src_tex_mem[i]);
    }
    for (int i = 0; i < VITA_DISPLAY_BUFFER_COUNT; ++i) {
        if (g_gxm.display_sync[i]) {
            sceGxmSyncObjectDestroy(g_gxm.display_sync[i]);
            g_gxm.display_sync[i] = NULL;
        }
        vita_vmem_free(&g_gxm.display_mem[i]);
    }

    if (g_gxm.render_target) {
        sceGxmDestroyRenderTarget(g_gxm.render_target);
        g_gxm.render_target = NULL;
    }
    if (g_gxm.context) {
        sceGxmDestroyContext(g_gxm.context);
        g_gxm.context = NULL;
    }
    vita_usse_free(&g_gxm.frag_usse_ring);
    vita_gpu_lpddr_free(&g_gxm.frag_ring);
    vita_gpu_lpddr_free(&g_gxm.vert_ring);
    vita_gpu_lpddr_free(&g_gxm.vdm_ring);
    free(g_gxm.ctx_host_mem); g_gxm.ctx_host_mem = NULL;

    sceGxmTerminate();
    g_gxm.stats.initialized = false;
}

uint8_t *vita_gxm_acquire_frame_buffer(uint32_t *out_stride_bytes) {
    if (out_stride_bytes) *out_stride_bytes = VITA_SRC_TEX_WIDTH * 4u;
    if (!g_gxm.stats.initialized) return NULL;
    return (uint8_t *)g_gxm.src_tex_mem[g_gxm.src_tex_idx].base;
}

void vita_gxm_clear_pillarbox(void) {
    if (!g_gxm.stats.initialized) return;
    sceGxmFinish(g_gxm.context);
    const uint32_t fb_bytes = VITA_DISPLAY_STRIDE * VITA_DISPLAY_HEIGHT * 4u;
    for (int i = 0; i < VITA_DISPLAY_BUFFER_COUNT; ++i) {
        memset(g_gxm.display_mem[i].base, 0, fb_bytes);
    }
}

void vita_gxm_present_frame(VitaAspectMode aspect, VitaScalingMode scaling) {
    if (!g_gxm.stats.initialized) return;
    uint64_t t0 = vita_time_us();

    VitaViewportQuad vp;
    vita_viewport_compute(aspect, VITA_DISPLAY_WIDTH, VITA_DISPLAY_HEIGHT,
                          VITA_SRC_TEX_WIDTH, VITA_SRC_TEX_HEIGHT, &vp);

    SceGxmTexture *tex = &g_gxm.src_tex[g_gxm.src_tex_idx];
    SceGxmTextureFilter filt = (scaling == VITA_SCALE_NEAREST)
        ? SCE_GXM_TEXTURE_FILTER_POINT
        : SCE_GXM_TEXTURE_FILTER_LINEAR;
    sceGxmTextureSetMinFilter(tex, filt);
    sceGxmTextureSetMagFilter(tex, filt);

    /* Single-scene TBDR pass — zero mid-scene flushes, no depth/stencil surface */
    int rc = sceGxmBeginScene(g_gxm.context,
                              0,
                              g_gxm.render_target,
                              NULL,
                              NULL,
                              g_gxm.display_sync[g_gxm.back_buf_idx],
                              &g_gxm.display_surf[g_gxm.back_buf_idx],
                              NULL);
    if (rc < 0) {
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_GPU, "gxm_begin_scene_failed",
                        "rc=0x%08X", (unsigned)rc);
        return;
    }

    sceGxmSetVertexProgram(g_gxm.context, g_gxm.vert_prog);
    sceGxmSetFragmentProgram(g_gxm.context, g_gxm.frag_prog);
    sceGxmSetFragmentTexture(g_gxm.context, 0, tex);

    if (!g_gxm.using_fallback_shader) {
        void *v_ubuf = NULL;
        int vrc = sceGxmReserveVertexDefaultUniformBuffer(g_gxm.context, &v_ubuf);
        void *f_ubuf = NULL;
        int frc = sceGxmReserveFragmentDefaultUniformBuffer(g_gxm.context, &f_ubuf);
        if (vrc < 0 || !v_ubuf || frc < 0 || !f_ubuf) {
            vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_GPU, "gxm_uniform_reserve_failed",
                            "vrc=0x%08X v_ubuf=%p frc=0x%08X f_ubuf=%p",
                            (unsigned)vrc, v_ubuf, (unsigned)frc, f_ubuf);
            sceGxmEndScene(g_gxm.context, NULL, NULL);
            return;
        }
        float v_rect[4]  = { vp.ndc_x0, vp.ndc_y0, vp.ndc_x1, vp.ndc_y1 };
        float uv_rect[4] = { vp.uv_u0,  vp.uv_v0,  vp.uv_u1,  vp.uv_v1 };
        if (g_gxm.u_viewport_rect) sceGxmSetUniformDataF(v_ubuf, g_gxm.u_viewport_rect, 0, 4, v_rect);
        if (g_gxm.u_uv_rect)       sceGxmSetUniformDataF(v_ubuf, g_gxm.u_uv_rect,       0, 4, uv_rect);

        float tex_params[4]  = { (float)VITA_SRC_TEX_WIDTH, (float)VITA_SRC_TEX_HEIGHT, vp.scale_x, vp.scale_y };
        float mode_params[4] = { (float)scaling, 0.0f, 0.0f, 0.0f };
        if (g_gxm.u_tex_params)  sceGxmSetUniformDataF(f_ubuf, g_gxm.u_tex_params,  0, 4, tex_params);
        if (g_gxm.u_mode_params) sceGxmSetUniformDataF(f_ubuf, g_gxm.u_mode_params, 0, 4, mode_params);

        sceGxmSetVertexStream(g_gxm.context, 0, g_gxm.quad_vb_mem.base);
        sceGxmDraw(g_gxm.context,
                   SCE_GXM_PRIMITIVE_TRIANGLE_FAN,
                   SCE_GXM_INDEX_FORMAT_U16,
                   g_gxm.quad_ib_mem.base,
                   4);
    } else {
        if (scaling == VITA_SCALE_SHARP_BILINEAR && !g_gxm.warned_sharp_fallback) {
            g_gxm.warned_sharp_fallback = true;
            vita_log_tagged(VITA_LOG_WARN, VITA_BOTTLENECK_GPU, "sharp_bilinear_fallback_linear",
                            "Sharp Bilinear requested without Cg/GXP cache or libshacccg.suprx; using Linear fallback");
        }
        void *v_ubuf = NULL;
        int vrc = sceGxmReserveVertexDefaultUniformBuffer(g_gxm.context, &v_ubuf);
        if (vrc < 0 || !v_ubuf) {
            vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_GPU, "gxm_fallback_uniform_reserve_failed",
                            "vrc=0x%08X v_ubuf=%p", (unsigned)vrc, v_ubuf);
            sceGxmEndScene(g_gxm.context, NULL, NULL);
            return;
        }
        /* precompiled_blit_v.h expects position=(x0, x1, y0, y1), texcoord=(u0, u1, v0, v1) */
        float pos[4] = { vp.ndc_x0, vp.ndc_x1, vp.ndc_y0, vp.ndc_y1 };
        float uv[4]  = { vp.uv_u0,  vp.uv_u1,  vp.uv_v0,  vp.uv_v1 };
        if (g_gxm.u_fb_position) sceGxmSetUniformDataF(v_ubuf, g_gxm.u_fb_position, 0, 4, pos);
        if (g_gxm.u_fb_texcoord) sceGxmSetUniformDataF(v_ubuf, g_gxm.u_fb_texcoord, 0, 4, uv);

        sceGxmDraw(g_gxm.context,
                   SCE_GXM_PRIMITIVE_TRIANGLE_FAN,
                   SCE_GXM_INDEX_FORMAT_U16,
                   g_gxm.quad_ib_mem.base,
                   4);
    }

    sceGxmEndScene(g_gxm.context, NULL, NULL);

    GxmDisplayData dd;
    dd.address = g_gxm.display_mem[g_gxm.back_buf_idx].base;
    sceGxmDisplayQueueAddEntry(g_gxm.display_sync[g_gxm.front_buf_idx],
                               g_gxm.display_sync[g_gxm.back_buf_idx],
                               &dd);

    g_gxm.front_buf_idx = g_gxm.back_buf_idx;
    g_gxm.back_buf_idx  = (g_gxm.back_buf_idx + 1) % VITA_DISPLAY_BUFFER_COUNT;
    g_gxm.src_tex_idx   = (g_gxm.src_tex_idx  + 1) % VITA_SRC_TEX_COUNT;

    uint64_t t1 = vita_time_us();
    g_gxm.stats.scaling_mode     = scaling;
    g_gxm.stats.aspect_mode      = aspect;
    g_gxm.stats.last_present_us  = (double)((t1 >= t0) ? (t1 - t0) : 0u);
    g_gxm.stats.frames_presented++;
}

void vita_gxm_get_stats(VitaGxmStats *out_stats) {
    if (out_stats) *out_stats = g_gxm.stats;
}

#else /* Host stub so non-Vita tools/tests can inspect types cleanly */

static VitaGxmStats g_host_gxm_stats;
static uint8_t g_host_fb[VITA_SRC_TEX_WIDTH * VITA_SRC_TEX_HEIGHT * 4u];

bool vita_gxm_init(void) {
    memset(&g_host_gxm_stats, 0, sizeof(g_host_gxm_stats));
    g_host_gxm_stats.initialized = true;
    return true;
}
void vita_gxm_shutdown(void) { g_host_gxm_stats.initialized = false; }
uint8_t *vita_gxm_acquire_frame_buffer(uint32_t *out_stride_bytes) {
    if (out_stride_bytes) *out_stride_bytes = VITA_SRC_TEX_WIDTH * 4u;
    return g_host_fb;
}
void vita_gxm_clear_pillarbox(void) {}
void vita_gxm_present_frame(VitaAspectMode aspect, VitaScalingMode scaling) {
    g_host_gxm_stats.aspect_mode  = aspect;
    g_host_gxm_stats.scaling_mode = scaling;
    g_host_gxm_stats.frames_presented++;
}
void vita_gxm_get_stats(VitaGxmStats *out_stats) {
    if (out_stats) *out_stats = g_host_gxm_stats;
}
#endif
