#include "vita_rom_verify.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Verified retail DKC1 USA v1.0 headerless SHA-256:
 * fa8cacf5bbfc39ee6bbaa557adf89133d60d42f6cf9e1db30d5a36a469f74d15 */
static const uint8_t kDkc1UsaV10Sha256[32] = {
    0xfa, 0x8c, 0xac, 0xf5, 0xbb, 0xfc, 0x39, 0xee,
    0x6b, 0xba, 0xa5, 0x57, 0xad, 0xf8, 0x91, 0x33,
    0xd6, 0x0d, 0x42, 0xf6, 0xcf, 0x9e, 0x1d, 0xb3,
    0x0d, 0x5a, 0x36, 0xa4, 0x69, 0xf7, 0x4d, 0x15
};

/* Verified retail DKC1 Europe (En,Fr,De) v1.0 headerless SHA-256:
 * dde314fea056445685b97f9c8b554d2be81ea1fe6ace935934592464908d05fb */
static const uint8_t kDkc1EuropeV10Sha256[32] = {
    0xdd, 0xe3, 0x14, 0xfe, 0xa0, 0x56, 0x44, 0x56,
    0x85, 0xb9, 0x7f, 0x9c, 0x8b, 0x55, 0x4d, 0x2b,
    0xe8, 0x1e, 0xa1, 0xfe, 0x6a, 0xce, 0x93, 0x59,
    0x34, 0x59, 0x24, 0x64, 0x90, 0x8d, 0x05, 0xfb
};

static const uint32_t kSha256K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
    0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
    0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
    0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

static inline uint32_t rotr32(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32u - n));
}

static void sha256_transform(uint32_t state[8], const uint8_t block[64]) {
    uint32_t w[64];
    for (int i = 0; i < 16; ++i) {
        w[i] = ((uint32_t)block[i * 4 + 0] << 24) |
               ((uint32_t)block[i * 4 + 1] << 16) |
               ((uint32_t)block[i * 4 + 2] << 8)  |
               ((uint32_t)block[i * 4 + 3]);
    }
    for (int i = 16; i < 64; ++i) {
        uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    uint32_t e = state[4], f = state[5], g = state[6], h = state[7];

    for (int i = 0; i < 64; ++i) {
        uint32_t S1   = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        uint32_t ch   = (e & f) ^ ((~e) & g);
        uint32_t temp1 = h + S1 + ch + kSha256K[i] + w[i];
        uint32_t S0   = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        uint32_t maj  = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temp2 = S0 + maj;

        h = g; g = f; f = e; e = d + temp1;
        d = c; c = b; b = a; a = temp1 + temp2;
    }

    state[0] += a; state[1] += b; state[2] += c; state[3] += d;
    state[4] += e; state[5] += f; state[6] += g; state[7] += h;
}

void vita_sha256(const uint8_t *data, size_t len, uint8_t out_digest[32]) {
    uint32_t state[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
    };

    size_t offset = 0;
    while (len - offset >= 64u) {
        sha256_transform(state, data + offset);
        offset += 64u;
    }

    uint8_t tail[128];
    memset(tail, 0, sizeof(tail));
    size_t rem = len - offset;
    if (rem > 0 && data) {
        memcpy(tail, data + offset, rem);
    }
    tail[rem] = 0x80u;

    size_t total_blocks = (rem + 9u <= 64u) ? 1u : 2u;
    uint64_t bit_len = (uint64_t)len * 8ULL;
    size_t len_pos = total_blocks * 64u - 8u;
    for (int i = 0; i < 8; ++i) {
        tail[len_pos + (size_t)i] = (uint8_t)(bit_len >> (56 - i * 8));
    }

    sha256_transform(state, tail);
    if (total_blocks == 2u) {
        sha256_transform(state, tail + 64u);
    }

    for (int i = 0; i < 8; ++i) {
        out_digest[i * 4 + 0] = (uint8_t)(state[i] >> 24);
        out_digest[i * 4 + 1] = (uint8_t)(state[i] >> 16);
        out_digest[i * 4 + 2] = (uint8_t)(state[i] >> 8);
        out_digest[i * 4 + 3] = (uint8_t)(state[i]);
    }
}

void vita_sha256_to_hex(const uint8_t digest[32], char out_hex[65]) {
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 32; ++i) {
        out_hex[i * 2 + 0] = hex[(digest[i] >> 4) & 0xFu];
        out_hex[i * 2 + 1] = hex[digest[i] & 0xFu];
    }
    out_hex[64] = '\0';
}

uint8_t vita_rom_stat78_for_region_code(uint8_t region_code) {
    /* SNES HiROM country codes 0x02..0x0C are PAL (Europe, Sweden, Germany, etc.). */
    return (region_code >= 0x02u && region_code <= 0x0Cu) ? 0x13u : 0x03u;
}

uint32_t vita_rom_read_nmi_vector(const uint8_t *payload, size_t payload_len) {
    if (!payload || payload_len < 0x10000u) {
        return 0x00A968u;
    }
    return (uint32_t)payload[DKC1_ROM_NATIVE_NMI_VEC_OFFSET] |
           ((uint32_t)payload[DKC1_ROM_NATIVE_NMI_VEC_OFFSET + 1u] << 8);
}

const char *vita_rom_region_name(VitaRomRegion region) {
    switch (region) {
        case VITA_ROM_REGION_USA_V10:    return "USA v1.0 (NTSC 60Hz)";
        case VITA_ROM_REGION_EUROPE_V10: return "Europe (En,Fr,De) v1.0 (PAL 50Hz)";
        default:                         return "Unknown";
    }
}

VitaRomStatus vita_rom_verify_buffer(const uint8_t *buf, size_t len,
                                     size_t *out_payload_offset,
                                     VitaRomVerifyResult *result) {
    VitaRomVerifyResult local;
    memset(&local, 0, sizeof(local));
    local.raw_file_size = len;

    if (!buf || len == 0) {
        local.status = VITA_ROM_BAD_SIZE;
        snprintf(local.message, sizeof(local.message), "empty ROM buffer");
        if (result) *result = local;
        return local.status;
    }

    size_t skip = ((len % 1024u) == DKC1_ROM_COPIER_HEADER_SIZE) ? DKC1_ROM_COPIER_HEADER_SIZE : 0u;
    size_t payload = len - skip;
    local.stripped_copier_header = (skip != 0u);
    local.payload_size = payload;
    if (out_payload_offset) *out_payload_offset = skip;

    const uint8_t *rom = buf + skip;
    if (payload >= 0x10000u) {
        local.header_region_code = rom[DKC1_ROM_HIROM_REGION_OFFSET];
        local.is_pal             = (vita_rom_stat78_for_region_code(local.header_region_code) == 0x13u);
        local.nmi_vector_pc      = vita_rom_read_nmi_vector(rom, payload);
    }

    vita_sha256(rom, payload, local.sha256);
    vita_sha256_to_hex(local.sha256, local.sha256_hex);

    if (payload != DKC1_ROM_EXPECTED_SIZE) {
        local.status = VITA_ROM_BAD_SIZE;
        snprintf(local.message, sizeof(local.message),
                 "invalid ROM size: got %lu bytes (expected %u bytes headerless)",
                 (unsigned long)payload, DKC1_ROM_EXPECTED_SIZE);
        if (result) *result = local;
        return local.status;
    }

    if (memcmp(local.sha256, kDkc1UsaV10Sha256, 32u) == 0) {
        local.region              = VITA_ROM_REGION_USA_V10;
        local.is_pal              = false;
        local.supports_widescreen = true;
    } else if (memcmp(local.sha256, kDkc1EuropeV10Sha256, 32u) == 0) {
        local.region              = VITA_ROM_REGION_EUROPE_V10;
        local.is_pal              = true;
        local.supports_widescreen = false; /* EU defaults to 4:3 (256x224) native */
    } else {
        local.status = VITA_ROM_BAD_HASH;
        snprintf(local.message, sizeof(local.message),
                 "ROM SHA-256 mismatch: got %.16s... (expected USA v1.0 %.16s... or Europe v1.0 %.16s...)",
                 local.sha256_hex, DKC1_ROM_USA_V10_SHA256_HEX, DKC1_ROM_EUROPE_V10_SHA256_HEX);
        if (result) *result = local;
        return local.status;
    }

    local.status = VITA_ROM_OK;
    snprintf(local.message, sizeof(local.message),
             "verified DKC1 %s (%lu bytes, region=0x%02X, NMI=$%06X%s)",
             vita_rom_region_name(local.region),
             (unsigned long)payload,
             (unsigned)local.header_region_code,
             (unsigned)local.nmi_vector_pc,
             local.stripped_copier_header ? ", stripped 512B copier header" : "");
    if (result) *result = local;
    return VITA_ROM_OK;
}

VitaRomStatus vita_rom_load_and_verify(const char *path,
                                       uint8_t **out_rom_buf,
                                       size_t *out_rom_size,
                                       VitaRomVerifyResult *result) {
    if (out_rom_buf) *out_rom_buf = NULL;
    if (out_rom_size) *out_rom_size = 0;

    VitaRomVerifyResult local;
    memset(&local, 0, sizeof(local));

    if (!path || !*path) {
        local.status = VITA_ROM_MISSING;
        snprintf(local.message, sizeof(local.message), "ROM path not specified");
        if (result) *result = local;
        return local.status;
    }

    FILE *fp = fopen(path, "rb");
    if (!fp) {
        local.status = VITA_ROM_MISSING;
        snprintf(local.message, sizeof(local.message),
                 "ROM not found at %s (copy legally dumped DKC1 USA v1.0 or Europe v1.0 .sfc here)", path);
        if (result) *result = local;
        return local.status;
    }

    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        local.status = VITA_ROM_IO_ERROR;
        snprintf(local.message, sizeof(local.message), "failed to seek ROM %s", path);
        if (result) *result = local;
        return local.status;
    }

    long fsize = ftell(fp);
    if (fsize <= 0 || fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        local.status = VITA_ROM_BAD_SIZE;
        snprintf(local.message, sizeof(local.message), "ROM file %s is empty or unreadable", path);
        if (result) *result = local;
        return local.status;
    }

    /* Guard against absurdly large files exhausting Vita RAM before verification */
    if ((size_t)fsize > (16u * 1024u * 1024u)) {
        fclose(fp);
        local.status = VITA_ROM_BAD_SIZE;
        local.raw_file_size = (size_t)fsize;
        snprintf(local.message, sizeof(local.message),
                 "ROM file %s too large (%ld bytes, expected 4 MiB)", path, fsize);
        if (result) *result = local;
        return local.status;
    }

    uint8_t *buf = (uint8_t *)malloc((size_t)fsize);
    if (!buf) {
        fclose(fp);
        local.status = VITA_ROM_OUT_OF_MEMORY;
        snprintf(local.message, sizeof(local.message), "out of memory loading %ld byte ROM", fsize);
        if (result) *result = local;
        return local.status;
    }

    /* Read in 256 KiB chunks to avoid large single-call sceIoRead storage issues on PS Vita */
    const size_t total_to_read = (size_t)fsize;
    size_t total_read = 0;
    while (total_read < total_to_read) {
        size_t chunk = total_to_read - total_read;
        if (chunk > (256u * 1024u)) chunk = 256u * 1024u;
        size_t got = fread(buf + total_read, 1, chunk, fp);
        if (got == 0) break;
        total_read += got;
    }
    if (total_read != total_to_read) {
        free(buf);
        fclose(fp);
        local.status = VITA_ROM_IO_ERROR;
        snprintf(local.message, sizeof(local.message), "short read while loading %s (%lu/%lu bytes)",
                 path, (unsigned long)total_read, (unsigned long)total_to_read);
        if (result) *result = local;
        return local.status;
    }
    fclose(fp);

    size_t offset = 0;
    VitaRomStatus st = vita_rom_verify_buffer(buf, (size_t)fsize, &offset, &local);
    if (st != VITA_ROM_OK) {
        free(buf);
        if (result) *result = local;
        return st;
    }

    if (out_rom_buf) {
        if (offset > 0) {
            memmove(buf, buf + offset, local.payload_size);
        }
        *out_rom_buf = buf;
        if (out_rom_size) *out_rom_size = local.payload_size;
    } else {
        free(buf);
        if (out_rom_size) *out_rom_size = local.payload_size;
    }

    if (result) *result = local;
    return VITA_ROM_OK;
}
