#ifndef DKC1_VITA_ROM_VERIFY_H
#define DKC1_VITA_ROM_VERIFY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DKC1_ROM_EXPECTED_SIZE          0x400000u /* 4 MiB headerless */
#define DKC1_ROM_COPIER_HEADER_SIZE     512u
#define DKC1_ROM_HIROM_REGION_OFFSET    0xFFD9u
#define DKC1_ROM_NATIVE_NMI_VEC_OFFSET  0xFFEAu

#define DKC1_ROM_USA_V10_SHA256_HEX \
    "fa8cacf5bbfc39ee6bbaa557adf89133d60d42f6cf9e1db30d5a36a469f74d15"
#define DKC1_ROM_EUROPE_V10_SHA256_HEX \
    "dde314fea056445685b97f9c8b554d2be81ea1fe6ace935934592464908d05fb"

/* Backwards-compatible alias for USA v1.0 hash */
#define DKC1_ROM_EXPECTED_SHA256_HEX DKC1_ROM_USA_V10_SHA256_HEX

typedef enum VitaRomStatus {
    VITA_ROM_OK = 0,
    VITA_ROM_MISSING,
    VITA_ROM_IO_ERROR,
    VITA_ROM_BAD_SIZE,
    VITA_ROM_BAD_HASH,
    VITA_ROM_OUT_OF_MEMORY
} VitaRomStatus;

typedef enum VitaRomRegion {
    VITA_ROM_REGION_UNKNOWN = 0,
    VITA_ROM_REGION_USA_V10,    /* NTSC 60 Hz, NMI $00:A968, full 16:9 widescreen */
    VITA_ROM_REGION_EUROPE_V10  /* PAL 50 Hz (En,Fr,De), NMI $00:A962, 4:3 native default */
} VitaRomRegion;

typedef struct VitaRomVerifyResult {
    VitaRomStatus status;
    VitaRomRegion region;
    size_t        raw_file_size;
    size_t        payload_size;
    bool          stripped_copier_header;
    uint8_t       header_region_code; /* SNES HiROM byte at 0xFFD9 (0x01=USA, 0x02=EUR) */
    bool          is_pal;
    uint32_t      nmi_vector_pc;      /* Native NMI vector from 0xFFEA..0xFFEB */
    bool          supports_widescreen;
    uint8_t       sha256[32];
    char          sha256_hex[65];
    char          message[256];
} VitaRomVerifyResult;

/* Pure SHA-256 helper (FIPS 180-4, zero external dependencies). */
void vita_sha256(const uint8_t *data, size_t len, uint8_t out_digest[32]);
void vita_sha256_to_hex(const uint8_t digest[32], char out_hex[65]);

/* Returns expected PPU STAT78 ($213F) base value for SNES HiROM region code:
 * 0x13 (PAL bit 4 set) for PAL regions 0x02..0x0C, 0x03 for NTSC. */
uint8_t vita_rom_stat78_for_region_code(uint8_t region_code);

/* Read native NMI vector PC24 (bank 00 folded) from headerless ROM payload. */
uint32_t vita_rom_read_nmi_vector(const uint8_t *payload, size_t payload_len);

const char *vita_rom_region_name(VitaRomRegion region);

/* Verify an in-memory ROM buffer (strips optional 512-byte copier header).
 * Accepts verified retail USA v1.0 and Europe (En,Fr,De) v1.0 dumps. */
VitaRomStatus vita_rom_verify_buffer(const uint8_t *buf, size_t len,
                                     size_t *out_payload_offset,
                                     VitaRomVerifyResult *result);

/* Load and verify a ROM file from disk (e.g. ux0:data/DKC1PsVita/dkc1.sfc).
 * If out_rom_buf is non-NULL and verification succeeds, caller owns the
 * malloc'd 4 MiB headerless buffer. If out_rom_buf is NULL, only verifies. */
VitaRomStatus vita_rom_load_and_verify(const char *path,
                                       uint8_t **out_rom_buf,
                                       size_t *out_rom_size,
                                       VitaRomVerifyResult *result);

#endif /* DKC1_VITA_ROM_VERIFY_H */
