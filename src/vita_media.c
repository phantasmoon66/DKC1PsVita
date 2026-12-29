#include "vita_media.h"
#include "vita_log.h"

#include <string.h>

#ifdef __vita__
#include <psp2/sysmodule.h>
#endif

static VitaMediaCaps g_media_caps;

void vita_media_init(void) {
    memset(&g_media_caps, 0, sizeof(g_media_caps));
#ifdef __vita__
    int rc_av = sceSysmoduleLoadModule(SCE_SYSMODULE_AVPLAYER);
    g_media_caps.avplayer_hw_loaded = (rc_av >= 0);

    int rc_ad = sceSysmoduleLoadModule(SCE_SYSMODULE_AUDIOCODEC);
    g_media_caps.audiodec_hw_loaded = (rc_ad >= 0);

    vita_log_tagged(VITA_LOG_PERF, VITA_BOTTLENECK_CPU, "hardware_media_policy_init",
                    "HW_H264_AAC(SceAvPlayer)=%s(0x%08X) HW_AUDIODEC(SceAudiodec)=%s(0x%08X) policy=HW_primary_SW_secondary_only",
                    g_media_caps.avplayer_hw_loaded ? "ready" : "unavailable", (unsigned)rc_av,
                    g_media_caps.audiodec_hw_loaded ? "ready" : "unavailable", (unsigned)rc_ad);
#else
    g_media_caps.avplayer_hw_loaded = true;
    g_media_caps.audiodec_hw_loaded = true;
#endif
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
}

VitaMediaDecodePath vita_media_select_path(bool is_primary_stream, bool is_video) {
    if (is_primary_stream) {
        if (is_video && g_media_caps.avplayer_hw_loaded) {
            return VITA_MEDIA_PATH_HW_AVPLAYER;
        }
        if (!is_video && g_media_caps.audiodec_hw_loaded) {
            return VITA_MEDIA_PATH_HW_AUDIOCODEC;
        }
        if (g_media_caps.avplayer_hw_loaded) {
            return VITA_MEDIA_PATH_HW_AVPLAYER;
        }
    }
    /* Software decode reserved for simultaneous secondary streams or absent HW module */
    return VITA_MEDIA_PATH_SW_SECONDARY;
}

void vita_media_get_caps(VitaMediaCaps *out_caps) {
    if (out_caps) *out_caps = g_media_caps;
}
