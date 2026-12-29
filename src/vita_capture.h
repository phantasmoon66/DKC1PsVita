#ifndef DKC1_VITA_CAPTURE_H
#define DKC1_VITA_CAPTURE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* Ensures capture directory exists (creates parent ux0:data/DKC1PsVita if on Vita). */
bool vita_capture_ensure_dir(const char *dir_path);

/* Save a BGRX8888 framebuffer ([B, G, R, X] per pixel, stride_bytes >= width*4)
 * as a valid 24-bit RGB PNG (self-contained stored-DEFLATE + CRC32 + Adler32;
 * zero libpng/libz dependency). */
bool vita_capture_save_png_bgrx(const char *path,
                                const uint8_t *bgrx_pixels,
                                uint32_t width, uint32_t height,
                                uint32_t stride_bytes);

/* Save a BGRX8888 framebuffer as a tightly packed RAW binary dump (width*height*4 bytes). */
bool vita_capture_save_raw_bgrx(const char *path,
                                const uint8_t *bgrx_pixels,
                                uint32_t width, uint32_t height,
                                uint32_t stride_bytes);

/* Save one frame of a numbered motion frame-burst sequence (`<dir>/burst_<id>_<idx>.raw` or `.png`). */
bool vita_capture_save_burst_frame(const char *dir_path,
                                   uint32_t burst_id, uint32_t frame_index,
                                   bool as_png,
                                   const uint8_t *bgrx_pixels,
                                   uint32_t width, uint32_t height,
                                   uint32_t stride_bytes);

/* Streaming animated GIF89a motion recorder (256-color 6x6x6 + gray palette,
 * valid LZW bitstream, NETSCAPE2.0 loop block). */
typedef struct VitaGifRecorder {
    FILE    *fp;
    uint16_t width;
    uint16_t height;
    uint32_t frames_written;
    bool     active;
} VitaGifRecorder;

bool vita_gif_begin(VitaGifRecorder *rec, const char *path,
                    uint16_t width, uint16_t height);
bool vita_gif_add_frame_bgrx(VitaGifRecorder *rec,
                             const uint8_t *bgrx_pixels,
                             uint32_t stride_bytes,
                             uint16_t delay_cs);
bool vita_gif_finish(VitaGifRecorder *rec);

/* Helper exposed for unit tests: computes IEEE 802.3 CRC32. */
uint32_t vita_capture_crc32(const uint8_t *data, size_t len);

#endif /* DKC1_VITA_CAPTURE_H */
