#ifndef DKC1_VITA_ROM_VERIFY_H
#define DKC1_VITA_ROM_VERIFY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DKC1_ROM_EXPECTED_SIZE      0x400000u /* 4 MiB headerless USA v1.0 */
#define DKC1_ROM_COPIER_HEADER_SIZE 512u
#define DKC1_ROM_EXPECTED_SHA256_HEX \
    "fa8cacf5bbfc39ee6bbaa557adf89133d60d42f6cf9e1db30d5a36a469f74d15"

typedef enum VitaRomStatus {
    VITA_ROM_OK = 0,
    VITA_ROM_MISSING,
    VITA_ROM_IO_ERROR,
    VITA_ROM_BAD_SIZE,
    VITA_ROM_BAD_HASH,
    VITA_ROM_OUT_OF_MEMORY
} VitaRomStatus;

typedef struct VitaRomVerifyResult {
    VitaRomStatus status;
    size_t        raw_file_size;
    size_t        payload_size;
    bool          stripped_copier_header;
    uint8_t       sha256[32];
    char          sha256_hex[65];
    char          message[256];
} VitaRomVerifyResult;

/* Pure SHA-256 helper (FIPS 180-4, zero external dependencies). */
void vita_sha256(const uint8_t *data, size_t len, uint8_t out_digest[32]);
void vita_sha256_to_hex(const uint8_t digest[32], char out_hex[65]);

/* Verify an in-memory ROM buffer (strips optional 512-byte copier header).
 * If out_payload_offset is non-NULL, stores 0 or 512. */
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
