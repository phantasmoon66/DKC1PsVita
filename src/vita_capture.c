#include "vita_capture.h"
#include "vita_log.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#ifdef __vita__
#include <psp2/io/stat.h>
#else
#include <sys/stat.h>
#include <sys/types.h>
#endif

static void write_be32(uint8_t dst[4], uint32_t v) {
    dst[0] = (uint8_t)((v >> 24) & 0xFFu);
    dst[1] = (uint8_t)((v >> 16) & 0xFFu);
    dst[2] = (uint8_t)((v >> 8)  & 0xFFu);
    dst[3] = (uint8_t)(v & 0xFFu);
}

static void write_le16(uint8_t dst[2], uint16_t v) {
    dst[0] = (uint8_t)(v & 0xFFu);
    dst[1] = (uint8_t)((v >> 8) & 0xFFu);
}

uint32_t vita_capture_crc32(const uint8_t *data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint32_t)data[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = -(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

static uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint32_t)data[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = -(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return crc;
}

bool vita_capture_ensure_dir(const char *dir_path) {
    if (!dir_path || !*dir_path) return false;
#ifdef __vita__
    sceIoMkdir("ux0:data/DKC1PsVita", 0777);
    int rc = sceIoMkdir(dir_path, 0777);
    /* 0x80010011 = SCE_ERROR_ERRNO_EEXIST */
    return (rc >= 0 || rc == (int)0x80010011);
#else
    int rc = mkdir(dir_path, 0755);
    return (rc == 0 || errno == EEXIST);
#endif
}

static bool png_write_chunk(FILE *fp, const char type[4], const uint8_t *data, uint32_t len) {
    uint8_t hdr[8];
    write_be32(hdr, len);
    memcpy(hdr + 4, type, 4);
    if (fwrite(hdr, 1, 8, fp) != 8) return false;
    if (len > 0 && fwrite(data, 1, len, fp) != len) return false;

    uint32_t crc = 0xFFFFFFFFu;
    crc = crc32_update(crc, (const uint8_t *)type, 4);
    if (len > 0) crc = crc32_update(crc, data, len);
    uint8_t crc_be[4];
    write_be32(crc_be, ~crc);
    return fwrite(crc_be, 1, 4, fp) == 4;
}

bool vita_capture_save_png_bgrx(const char *path,
                                const uint8_t *bgrx_pixels,
                                uint32_t width, uint32_t height,
                                uint32_t stride_bytes) {
    if (!path || !bgrx_pixels || width == 0 || height == 0 || stride_bytes < width * 4u) {
        return false;
    }

    const size_t row_bytes = 1u + (size_t)width * 3u;
    const size_t raw_size  = row_bytes * (size_t)height;
    /* Stored DEFLATE splits into <= 65535-byte blocks, each with 5-byte header */
    const size_t max_block = 65535u;
    const size_t num_blocks = (raw_size + max_block - 1u) / max_block;
    const size_t zlib_size  = 2u + raw_size + num_blocks * 5u + 4u;

    uint8_t *raw = (uint8_t *)malloc(raw_size);
    uint8_t *zbuf = (uint8_t *)malloc(zlib_size);
    if (!raw || !zbuf) {
        free(raw);
        free(zbuf);
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_RAM, "png_capture_oom",
                        "failed to allocate %lu bytes for %ux%u PNG capture",
                        (unsigned long)(raw_size + zlib_size), width, height);
        return false;
    }

    /* Convert BGRX8888 -> RGB888 scanlines with filter byte 0 and compute Adler-32 */
    uint32_t adler_s1 = 1u;
    uint32_t adler_s2 = 0u;
    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t *src = bgrx_pixels + (size_t)y * stride_bytes;
        uint8_t *dst = raw + (size_t)y * row_bytes;
        dst[0] = 0u; /* PNG Filter Type 0 (None) */
        for (uint32_t x = 0; x < width; ++x) {
            dst[1u + x * 3u + 0] = src[x * 4u + 2]; /* R */
            dst[1u + x * 3u + 1] = src[x * 4u + 1]; /* G */
            dst[1u + x * 3u + 2] = src[x * 4u + 0]; /* B */
        }
        for (size_t k = 0; k < row_bytes; ++k) {
            adler_s1 += dst[k];
            if (adler_s1 >= 65521u) adler_s1 -= 65521u;
            adler_s2 += adler_s1;
            if (adler_s2 >= 65521u) adler_s2 -= 65521u;
        }
    }

    /* Build RFC 1950 zlib stream containing RFC 1951 stored DEFLATE blocks */
    size_t zp = 0;
    zbuf[zp++] = 0x78u; /* CMF: deflate, 32K window */
    zbuf[zp++] = 0x01u; /* FLG: no dict, check bits (0x7801 % 31 == 0) */

    size_t pos = 0;
    while (pos < raw_size) {
        size_t chunk = raw_size - pos;
        if (chunk > max_block) chunk = max_block;
        bool is_final = (pos + chunk == raw_size);
        zbuf[zp++] = is_final ? 0x01u : 0x00u; /* BFINAL | BTYPE=00 (stored) */
        uint16_t len16 = (uint16_t)chunk;
        uint16_t nlen16 = (uint16_t)(~len16);
        write_le16(zbuf + zp, len16);  zp += 2;
        write_le16(zbuf + zp, nlen16); zp += 2;
        memcpy(zbuf + zp, raw + pos, chunk);
        zp += chunk;
        pos += chunk;
    }

    uint32_t adler32 = (adler_s2 << 16) | adler_s1;
    write_be32(zbuf + zp, adler32);
    zp += 4;

    FILE *fp = fopen(path, "wb");
    if (!fp) {
        free(raw);
        free(zbuf);
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_BANDWIDTH, "png_capture_open_failed",
                        "cannot open %s for writing", path);
        return false;
    }

    static const uint8_t kPngSig[8] = { 0x89u, 'P', 'N', 'G', 0x0Du, 0x0Au, 0x1Au, 0x0Au };
    uint8_t ihdr[13];
    write_be32(ihdr + 0, width);
    write_be32(ihdr + 4, height);
    ihdr[8]  = 8u; /* bit depth */
    ihdr[9]  = 2u; /* color type 2: RGB */
    ihdr[10] = 0u; /* compression */
    ihdr[11] = 0u; /* filter */
    ihdr[12] = 0u; /* interlace */

    bool ok = (fwrite(kPngSig, 1, 8, fp) == 8);
    if (ok) ok = png_write_chunk(fp, "IHDR", ihdr, 13u);
    if (ok) ok = png_write_chunk(fp, "IDAT", zbuf, (uint32_t)zp);
    if (ok) ok = png_write_chunk(fp, "IEND", NULL, 0u);
    if (fclose(fp) != 0) ok = false;

    free(raw);
    free(zbuf);
    return ok;
}

bool vita_capture_save_raw_bgrx(const char *path,
                                const uint8_t *bgrx_pixels,
                                uint32_t width, uint32_t height,
                                uint32_t stride_bytes) {
    if (!path || !bgrx_pixels || width == 0 || height == 0 || stride_bytes < width * 4u) {
        return false;
    }
    FILE *fp = fopen(path, "wb");
    if (!fp) {
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_BANDWIDTH, "raw_capture_open_failed",
                        "cannot open %s for writing", path);
        return false;
    }
    const size_t row_bytes = (size_t)width * 4u;
    bool ok = true;
    for (uint32_t y = 0; y < height; ++y) {
        if (fwrite(bgrx_pixels + (size_t)y * stride_bytes, 1, row_bytes, fp) != row_bytes) {
            ok = false;
            break;
        }
    }
    if (fclose(fp) != 0) ok = false;
    return ok;
}

bool vita_capture_save_burst_frame(const char *dir_path,
                                   uint32_t burst_id, uint32_t frame_index,
                                   bool as_png,
                                   const uint8_t *bgrx_pixels,
                                   uint32_t width, uint32_t height,
                                   uint32_t stride_bytes) {
    if (!dir_path || !*dir_path) return false;
    vita_capture_ensure_dir(dir_path);

    char path[256];
    snprintf(path, sizeof(path), "%s/burst_%04u_%04u.%s",
             dir_path, burst_id, frame_index, as_png ? "png" : "raw");
    if (as_png) {
        return vita_capture_save_png_bgrx(path, bgrx_pixels, width, height, stride_bytes);
    }
    return vita_capture_save_raw_bgrx(path, bgrx_pixels, width, height, stride_bytes);
}

/* ============================================================================
 * Self-contained GIF89a animated encoder (6x6x6 RGB cube + 40-step gray table)
 * Uses valid 9-bit LZW with periodic Clear Code (256) every 250 symbols so the
 * code table never exceeds 9 bits (512 entries) — fast, deterministic, tiny RAM.
 * ============================================================================ */

static uint8_t rgb_to_gif_index(uint8_t r, uint8_t g, uint8_t b) {
    /* Indices 0..215: 6x6x6 RGB cube */
    uint8_t ri = (uint8_t)((r * 5u + 127u) / 255u);
    uint8_t gi = (uint8_t)((g * 5u + 127u) / 255u);
    uint8_t bi = (uint8_t)((b * 5u + 127u) / 255u);
    return (uint8_t)(ri * 36u + gi * 6u + bi);
}

typedef struct GifBitWriter {
    FILE    *fp;
    uint32_t accum;
    int      bits;
    uint8_t  sub[255];
    uint8_t  sub_len;
    bool     error;
} GifBitWriter;

static void gif_flush_subblock(GifBitWriter *bw) {
    if (bw->sub_len == 0 || bw->error) return;
    if (fputc(bw->sub_len, bw->fp) == EOF ||
        fwrite(bw->sub, 1, bw->sub_len, bw->fp) != bw->sub_len) {
        bw->error = true;
    }
    bw->sub_len = 0;
}

static void gif_emit_code9(GifBitWriter *bw, uint16_t code) {
    bw->accum |= ((uint32_t)code << bw->bits);
    bw->bits += 9;
    while (bw->bits >= 8) {
        bw->sub[bw->sub_len++] = (uint8_t)(bw->accum & 0xFFu);
        bw->accum >>= 8;
        bw->bits -= 8;
        if (bw->sub_len == 255u) {
            gif_flush_subblock(bw);
        }
    }
}

static void gif_finish_bits(GifBitWriter *bw) {
    if (bw->bits > 0) {
        bw->sub[bw->sub_len++] = (uint8_t)(bw->accum & 0xFFu);
        bw->accum = 0;
        bw->bits = 0;
    }
    gif_flush_subblock(bw);
    if (!bw->error && fputc(0, bw->fp) == EOF) {
        bw->error = true;
    }
}

bool vita_gif_begin(VitaGifRecorder *rec, const char *path,
                    uint16_t width, uint16_t height) {
    if (!rec || !path || width == 0 || height == 0) return false;
    memset(rec, 0, sizeof(*rec));

    FILE *fp = fopen(path, "wb");
    if (!fp) {
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_BANDWIDTH, "gif_open_failed",
                        "cannot open %s for GIF89a recording", path);
        return false;
    }

    /* Header + Logical Screen Descriptor (256-color Global Color Table) */
    uint8_t hdr[13];
    memcpy(hdr, "GIF89a", 6);
    write_le16(hdr + 6, width);
    write_le16(hdr + 8, height);
    hdr[10] = 0xF7u; /* GCT flag=1, color res=7 (8-bit), sort=0, size=7 (256 entries) */
    hdr[11] = 0u;    /* background index */
    hdr[12] = 0u;    /* pixel aspect ratio */

    /* 256-entry Global Color Table (768 bytes) */
    uint8_t gct[256 * 3];
    size_t idx = 0;
    for (int r = 0; r < 6; ++r) {
        for (int g = 0; g < 6; ++g) {
            for (int b = 0; b < 6; ++b) {
                gct[idx * 3 + 0] = (uint8_t)(r * 51);
                gct[idx * 3 + 1] = (uint8_t)(g * 51);
                gct[idx * 3 + 2] = (uint8_t)(b * 51);
                idx++;
            }
        }
    }
    for (int k = 0; k < 40; ++k) {
        uint8_t v = (uint8_t)((k * 255) / 39);
        gct[idx * 3 + 0] = v;
        gct[idx * 3 + 1] = v;
        gct[idx * 3 + 2] = v;
        idx++;
    }

    /* NETSCAPE2.0 Application Extension (infinite loop) */
    static const uint8_t kNetscapeExt[19] = {
        0x21u, 0xFFu, 0x0Bu,
        'N','E','T','S','C','A','P','E','2','.','0',
        0x03u, 0x01u, 0x00u, 0x00u, 0x00u
    };

    bool ok = (fwrite(hdr, 1, sizeof(hdr), fp) == sizeof(hdr)) &&
              (fwrite(gct, 1, sizeof(gct), fp) == sizeof(gct)) &&
              (fwrite(kNetscapeExt, 1, sizeof(kNetscapeExt), fp) == sizeof(kNetscapeExt));
    if (!ok) {
        fclose(fp);
        return false;
    }

    rec->fp             = fp;
    rec->width          = width;
    rec->height         = height;
    rec->frames_written = 0;
    rec->active         = true;
    return true;
}

bool vita_gif_add_frame_bgrx(VitaGifRecorder *rec,
                             const uint8_t *bgrx_pixels,
                             uint32_t stride_bytes,
                             uint16_t delay_cs) {
    if (!rec || !rec->active || !rec->fp || !bgrx_pixels) return false;
    if (stride_bytes < (uint32_t)rec->width * 4u) return false;

    /* Graphic Control Extension */
    uint8_t gce[8];
    gce[0] = 0x21u;
    gce[1] = 0xF9u;
    gce[2] = 0x04u;
    gce[3] = 0x04u; /* disposal=1 (do not dispose), no transparency */
    write_le16(gce + 4, delay_cs ? delay_cs : 2u);
    gce[6] = 0x00u;
    gce[7] = 0x00u;

    /* Image Descriptor */
    uint8_t img[10];
    img[0] = 0x2Cu;
    write_le16(img + 1, 0u);
    write_le16(img + 3, 0u);
    write_le16(img + 5, rec->width);
    write_le16(img + 7, rec->height);
    img[9] = 0x00u; /* use GCT, non-interlaced */

    if (fwrite(gce, 1, sizeof(gce), rec->fp) != sizeof(gce) ||
        fwrite(img, 1, sizeof(img), rec->fp) != sizeof(img)) {
        return false;
    }

    /* LZW Minimum Code Size = 8 (Clear=256, EOI=257, codes emitted in 9-bit chunks) */
    if (fputc(8, rec->fp) == EOF) return false;

    GifBitWriter bw;
    memset(&bw, 0, sizeof(bw));
    bw.fp = rec->fp;

    const uint16_t kClearCode = 256u;
    const uint16_t kEoiCode   = 257u;
    uint32_t emitted_since_clear = 0;

    gif_emit_code9(&bw, kClearCode);

    for (uint16_t y = 0; y < rec->height; ++y) {
        const uint8_t *row = bgrx_pixels + (size_t)y * stride_bytes;
        for (uint16_t x = 0; x < rec->width; ++x) {
            uint8_t b = row[x * 4u + 0];
            uint8_t g = row[x * 4u + 1];
            uint8_t r = row[x * 4u + 2];
            gif_emit_code9(&bw, (uint16_t)rgb_to_gif_index(r, g, b));
            emitted_since_clear++;
            /* Emit Clear Code before decoder table would grow from 9-bit to 10-bit
             * (258 + 250 = 508 < 512) so every standard GIF decoder stays locked at 9 bits. */
            if (emitted_since_clear >= 250u) {
                gif_emit_code9(&bw, kClearCode);
                emitted_since_clear = 0;
            }
        }
    }

    gif_emit_code9(&bw, kEoiCode);
    gif_finish_bits(&bw);

    if (bw.error) return false;
    rec->frames_written++;
    return true;
}

bool vita_gif_finish(VitaGifRecorder *rec) {
    if (!rec || !rec->active || !rec->fp) return false;
    bool ok = (fputc(0x3Bu, rec->fp) != EOF); /* GIF Trailer */
    if (fclose(rec->fp) != 0) ok = false;
    rec->fp = NULL;
    rec->active = false;
    return ok;
}
