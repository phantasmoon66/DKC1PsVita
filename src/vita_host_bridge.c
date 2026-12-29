/* PlayStation Vita host bridge for upstream DKC1Recomp + snesrecomp engine.
 * Provides g_new_ppu, Die, thread-safe RtlApuLock/Unlock (SceKernelLwMutexWork
 * for Core 3 audio safety), and host_report_* adapters routed through vita_log. */

#include "host_report.h"
#include "spc_player.h"
#include "types.h"
#include "vita_log.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef __vita__
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#endif

bool g_new_ppu = true;

#ifdef __vita__
static SceKernelLwMutexWork g_apu_mutex;
static bool g_apu_mutex_init = false;
#endif

void vita_host_bridge_init(void) {
#ifdef __vita__
    if (!g_apu_mutex_init) {
        if (sceKernelCreateLwMutex(&g_apu_mutex, "dkc1_apu_mtx", 0, 0, NULL) >= 0) {
            g_apu_mutex_init = true;
        }
    }
#endif
}

void vita_host_bridge_shutdown(void) {
#ifdef __vita__
    if (g_apu_mutex_init) {
        sceKernelDeleteLwMutex(&g_apu_mutex);
        g_apu_mutex_init = false;
    }
#endif
}

static void VitaSpcInitialize(SpcPlayer *player) { (void)player; }
static void VitaSpcUpload(SpcPlayer *player, const uint8_t *data) {
    (void)player;
    (void)data;
}

static SpcPlayer g_vita_spc_player = {
    .initialize = VitaSpcInitialize,
    .upload     = VitaSpcUpload,
};

SpcPlayer *g_spc_player = &g_vita_spc_player;

void NORETURN Die(const char *error) {
    vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_CPU, "engine_fatal_die",
                    "%s", error ? error : "unknown engine fatal error");
    vita_log_shutdown();
#ifdef __vita__
    sceKernelExitProcess(1);
#endif
    exit(EXIT_FAILURE);
}

void RtlApuLock(void) {
#ifdef __vita__
    if (g_apu_mutex_init) {
        sceKernelLockLwMutex(&g_apu_mutex, 1, NULL);
    }
#endif
}

void RtlApuUnlock(void) {
#ifdef __vita__
    if (g_apu_mutex_init) {
        sceKernelUnlockLwMutex(&g_apu_mutex, 1);
    }
#endif
}

void host_report_init(const char *game_name, const char *build_version) {
    vita_log_info("host_report_init: %s (%s)",
                  game_name ? game_name : "DKC1PsVita",
                  build_version ? build_version : "vita");
}

void host_report_set_output_directory(const char *directory) { (void)directory; }

void host_report_breadcrumb(const char *format, ...) {
    (void)format;
}

void host_report_fatal(const char *message) {
    vita_log_tagged(VITA_LOG_ERROR, VITA_BOTTLENECK_CPU, "host_report_fatal",
                    "%s", message ? message : "unknown");
}

int host_report_has_fatal(void) { return 0; }
void host_report_dump_json(FILE *stream) { (void)stream; }
const char *host_report_write_minidump(void *info) { (void)info; return NULL; }
const char *host_report_preserve_crash_copy(const char *path) { (void)path; return NULL; }
void host_report_crash_test_tick(void) {}
