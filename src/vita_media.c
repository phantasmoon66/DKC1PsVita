#include "vita_media.h"
#include "vita_log.h"

#include <string.h>

#ifdef __vita__
#include <psp2/sysmodule.h>
#endif

static VitaMediaCaps g_media_caps;
static bool          g_avplayer_probed = false;
static bool          g_audiodec_probed = false;

static void ensure_avplayer_loaded(void) {
    if (g_avplayer_probed) return;
    g_avplayer_probed = true;
#ifdef __vita__
    int rc = sceSysmoduleLoadModule(SCE_SYSMODULE_AVPLAYER);
    g_media_caps.avplayer_hw_loaded = (rc >= 0);
    vita_log_tagged(VITA_LOG_PERF, VITA_BOTTLENECK_CPU, "hardware_media_lazy_load",
                    "HW_H264_AAC(SceAvPlayer)=%s(0x%08X)",
                    g_media_caps.avplayer_hw_loaded ? "ready" : "unavailable", (unsigned)rc);
#else
    g_media_caps.avplayer_hw_loaded = true;
#endif
}

static void ensure_audiodec_loaded(void) {
    if (g_audiodec_probed) return;
    g_audiodec_probed = true;
#ifdef __vita__
    int rc = sceSysmoduleLoadModule(SCE_SYSMODULE_AUDIOCODEC);
    g_media_caps.audiodec_hw_loaded = (rc >= 0);
    vita_log_tagged(VITA_LOG_PERF, VITA_BOTTLENECK_CPU, "hardware_media_lazy_load",
                    "HW_AUDIODEC(SceAudiodec)=%s(0x%08X)",
                    g_media_caps.audiodec_hw_loaded ? "ready" : "unavailable", (unsigned)rc);
#else
    g_media_caps.audiodec_hw_loaded = true;
#endif
}

void vita_media_init(void) {
    memset(&g_media_caps, 0, sizeof(g_media_caps));
    g_avplayer_probed = false;
    g_audiodec_probed = false;
    /* Defer loading SceAvPlayer/SceAudiodec sysmodules until primary media
     * playback is actually requested so PHYCONT/RAM stay free for sceGxm & SceShaccCg. */
    vita_log_info("Media policy ready: HW H.264/AAC (SceAvPlayer) & SceAudiodec lazy-loaded on demand; SW secondary only");
}

void vita_media_shutdown(void) {
#ifdef __vita__
    if (g_media_caps.audiodec_hw_loaded) {
        sceSysmoduleUnloadModule(SCE_SYSMODULE_AUDIOCODEC);
        g_media_caps.audiodec_hw_loaded = false;
    }
    if (g_media_caps.avplayer_hw_loaded) {
        sceSysmoduleUnloadModule(SCE_SYSMODULE_AVPLAYER);
        g_media_caps.avplayer_hw_loaded = false;
    }
#endif
    g_avplayer_probed = false;
    g_audiodec_probed = false;
}

VitaMediaDecodePath vita_media_select_path(bool is_primary_stream, bool is_video) {
    if (is_primary_stream) {
        if (is_video) {
            ensure_avplayer_loaded();
            if (g_media_caps.avplayer_hw_loaded) {
                return VITA_MEDIA_PATH_HW_AVPLAYER;
            }
        } else {
            ensure_audiodec_loaded();
            if (g_media_caps.audiodec_hw_loaded) {
                return VITA_MEDIA_PATH_HW_AUDIOCODEC;
            }
            ensure_avplayer_loaded();
            if (g_media_caps.avplayer_hw_loaded) {
                return VITA_MEDIA_PATH_HW_AVPLAYER;
            }
        }
    }
    /* Software decode reserved for simultaneous secondary streams or absent HW module */
    return VITA_MEDIA_PATH_SW_SECONDARY;
}

void vita_media_get_caps(VitaMediaCaps *out_caps) {
    if (out_caps) *out_caps = g_media_caps;
}
