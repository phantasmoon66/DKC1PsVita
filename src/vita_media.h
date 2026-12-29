#ifndef DKC1_VITA_MEDIA_H
#define DKC1_VITA_MEDIA_H

#include <stdbool.h>

/* Hardware media codec policy for PS Vita:
 * - Primary video/audio streams use hardware H.264 + AAC (SCE_SYSMODULE_AVPLAYER)
 *   and hardware AAC/MP3/AT9 (SCE_SYSMODULE_AUDIOCODEC) to keep CPU load near zero
 *   at stock 333 MHz.
 * - Software decode is permitted ONLY for simultaneous secondary streams when
 *   the single hardware decoder slot is already occupied by the primary stream. */

typedef enum VitaMediaDecodePath {
    VITA_MEDIA_PATH_HW_AVPLAYER  = 0, /* Primary H.264 + AAC hardware decode */
    VITA_MEDIA_PATH_HW_AUDIOCODEC = 1, /* Primary AAC/MP3/AT9 hardware audio */
    VITA_MEDIA_PATH_SW_SECONDARY = 2  /* Simultaneous secondary stream only */
} VitaMediaDecodePath;

typedef struct VitaMediaCaps {
    bool avplayer_hw_loaded;   /* SCE_SYSMODULE_AVPLAYER (H.264 + AAC HW) */
    bool audiodec_hw_loaded;   /* SCE_SYSMODULE_AUDIOCODEC (AAC/MP3/AT9 HW) */
    bool primary_hw_in_use;
} VitaMediaCaps;

void vita_media_init(void);
void vita_media_shutdown(void);

/* Select hardware vs software decode path according to policy. */
VitaMediaDecodePath vita_media_select_path(bool is_primary_stream, bool is_video);

void vita_media_get_caps(VitaMediaCaps *out_caps);

#endif /* DKC1_VITA_MEDIA_H */
