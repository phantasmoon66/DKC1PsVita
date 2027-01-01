/* Vita-native atomic cartridge SRAM persistence (ux0:data/DKC1PsVita/saves/save.srm).
 * Replaces upstream desktop_sram.c for PlayStation Vita builds so saves land in
 * writable ux0: storage instead of read-only app0:. */

#include "desktop_sram.h"
#include "vita_log.h"
#include "vita_platform.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#ifdef __vita__
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#endif

static bool fail_sram(char *error, size_t size, const char *op) {
    if (error && size) {
        snprintf(error, size, "Cannot %s %s", op, VITA_SAVE_PATH);
    }
    return false;
}

bool Dkc1SramLoad(Dkc1SramStore *store, uint8_t *ram, size_t size,
                  char *error, size_t error_size) {
    memset(store, 0, sizeof(*store));
    if (!ram || size != kDkc1SramSize) {
        return fail_sram(error, error_size, "load (unexpected SRAM size)");
    }
    FILE *fp = fopen(VITA_SAVE_PATH, "rb");
    if (!fp) {
        if (errno != ENOENT) {
            return fail_sram(error, error_size, "read");
        }
        memcpy(store->persisted, ram, size);
        store->ready = true;
        return true;
    }
    uint8_t loaded[kDkc1SramSize];
    bool ok = (fread(loaded, 1, size, fp) == size) && (fgetc(fp) == EOF) && !ferror(fp);
    if (fclose(fp) != 0) ok = false;
    if (!ok) {
        return fail_sram(error, error_size, "load (expected 2048 bytes)");
    }
    memcpy(ram, loaded, size);
    memcpy(store->persisted, loaded, size);
    store->ready = true;
    vita_log_info("SRAM loaded from %s (%lu bytes)", VITA_SAVE_PATH, (unsigned long)size);
    return true;
}

bool Dkc1SramFlush(Dkc1SramStore *store, const uint8_t *ram, size_t size,
                   bool force, char *error, size_t error_size) {
    if (!store->ready) return true;
    if (!ram || size != kDkc1SramSize) {
        return fail_sram(error, error_size, "save (unexpected SRAM size)");
    }
    if (memcmp(store->persisted, ram, size) == 0) return true;
    if (!force && store->retry_frames) {
        store->retry_frames--;
        return true;
    }

#ifdef __vita__
    sceIoMkdir(VITA_DATA_ROOT, 0777);
    sceIoMkdir(VITA_SAVE_DIR, 0777);
#endif

    char tmp_path[128];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", VITA_SAVE_PATH);

    FILE *fp = fopen(tmp_path, "wb");
    bool ok = (fp != NULL);
    if (fp) {
        ok = (fwrite(ram, 1, size, fp) == size) && (fflush(fp) == 0);
        if (fclose(fp) != 0) ok = false;
    }
    if (ok) {
#ifdef __vita__
        (void)sceIoSync("ux0:", 0);
#endif
        remove(VITA_SAVE_PATH);
        ok = (rename(tmp_path, VITA_SAVE_PATH) == 0);
    }
    if (!ok) {
        remove(tmp_path);
        store->retry_frames = 60;
        vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_BANDWIDTH, "sram_flush_failed",
                        "failed to write %s", VITA_SAVE_PATH);
        return fail_sram(error, error_size, "write");
    }
    memcpy(store->persisted, ram, size);
    store->retry_frames = 0;
    return true;
}
