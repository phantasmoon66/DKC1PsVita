#include "vita_log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#ifdef __vita__
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/threadmgr.h>
#endif

static FILE *g_log_file = NULL;
#ifdef __vita__
static SceKernelLwMutexWork g_log_mutex;
static bool g_log_mutex_ready = false;
#endif

static const char *level_str(VitaLogLevel level) {
    switch (level) {
        case VITA_LOG_INFO:  return "INFO";
        case VITA_LOG_PERF:  return "PERF";
        case VITA_LOG_WARN:  return "WARN";
        case VITA_LOG_ERROR: return "ERR";
        default:             return "INFO";
    }
}

const char *vita_bottleneck_tag_str(VitaBottleneckTag tag) {
    switch (tag) {
        case VITA_BOTTLENECK_CPU:       return "[CPU-bound]";
        case VITA_BOTTLENECK_GPU:       return "[GPU-bound]";
        case VITA_BOTTLENECK_VMEM:      return "[VMEM-bound]";
        case VITA_BOTTLENECK_RAM:       return "[RAM-bound]";
        case VITA_BOTTLENECK_BANDWIDTH: return "[bandwidth-bound]";
        default:                        return "[CPU-bound]";
    }
}

const char *vita_bottleneck_not_bound_str(VitaBottleneckTag tag) {
    switch (tag) {
        case VITA_BOTTLENECK_CPU:       return "GPU,VMEM,RAM,bandwidth";
        case VITA_BOTTLENECK_GPU:       return "CPU,VMEM,RAM,bandwidth";
        case VITA_BOTTLENECK_VMEM:      return "CPU,GPU,RAM,bandwidth";
        case VITA_BOTTLENECK_RAM:       return "CPU,GPU,VMEM,bandwidth";
        case VITA_BOTTLENECK_BANDWIDTH: return "CPU,GPU,VMEM,RAM";
        default:                        return "GPU,VMEM,RAM,bandwidth";
    }
}

void vita_log_init(const char *log_file_path) {
#ifdef __vita__
    if (!g_log_mutex_ready) {
        if (sceKernelCreateLwMutex(&g_log_mutex, "dkc1_log_mtx", 0, 0, NULL) >= 0) {
            g_log_mutex_ready = true;
        }
    }
    sceIoMkdir("ux0:data/DKC1PsVita", 0777);
    sceIoMkdir("ux0:data/DKC1PsVita/logs", 0777);
#endif
    if (log_file_path && *log_file_path) {
        g_log_file = fopen(log_file_path, "wb");
    }
}

void vita_log_shutdown(void) {
#ifdef __vita__
    if (g_log_mutex_ready) {
        sceKernelLockLwMutex(&g_log_mutex, 1, NULL);
    }
#endif
    if (g_log_file) {
        fflush(g_log_file);
        fclose(g_log_file);
        g_log_file = NULL;
    }
#ifdef __vita__
    if (g_log_mutex_ready) {
        sceKernelUnlockLwMutex(&g_log_mutex, 1);
        sceKernelDeleteLwMutex(&g_log_mutex);
        g_log_mutex_ready = false;
    }
#endif
}

void vita_log_sync(void) {
#ifdef __vita__
    if (g_log_mutex_ready) {
        sceKernelLockLwMutex(&g_log_mutex, 1, NULL);
    }
    if (g_log_file) {
        fflush(g_log_file);
        (void)sceIoSync("ux0:", 0);
    }
    if (g_log_mutex_ready) {
        sceKernelUnlockLwMutex(&g_log_mutex, 1);
    }
#else
    if (g_log_file) {
        fflush(g_log_file);
    }
#endif
}

static void emit_line(const char *line) {
#ifdef __vita__
    if (g_log_mutex_ready) {
        sceKernelLockLwMutex(&g_log_mutex, 1, NULL);
    }
    sceClibPrintf("%s\n", line);
    if (g_log_file) {
        fprintf(g_log_file, "%s\n", line);
        fflush(g_log_file);
    }
    if (g_log_mutex_ready) {
        sceKernelUnlockLwMutex(&g_log_mutex, 1);
    }
#else
    fprintf(stderr, "%s\n", line);
    if (g_log_file) {
        fprintf(g_log_file, "%s\n", line);
        fflush(g_log_file);
    }
#endif
}

static int format_tagged_v(char *out_buf, size_t out_size,
                           VitaLogLevel level,
                           VitaBottleneckTag tag,
                           const char *cause,
                           const char *detail_fmt,
                           va_list args) {
    if (!out_buf || out_size == 0) {
        return -1;
    }
    char detail[384];
    detail[0] = '\0';
    if (detail_fmt && *detail_fmt) {
        vsnprintf(detail, sizeof(detail), detail_fmt, args);
    }

    const char *safe_cause = (cause && *cause) ? cause : "unspecified";
    int n = snprintf(out_buf, out_size,
                     "[%s]%s cause=%s | not-bound=%s%s%s",
                     level_str(level),
                     vita_bottleneck_tag_str(tag),
                     safe_cause,
                     vita_bottleneck_not_bound_str(tag),
                     detail[0] ? " | " : "",
                     detail);
    return n;
}

int vita_log_format_tagged(char *out_buf, size_t out_size,
                           VitaLogLevel level,
                           VitaBottleneckTag tag,
                           const char *cause,
                           const char *detail_fmt, ...) {
    va_list args;
    va_start(args, detail_fmt);
    int n = format_tagged_v(out_buf, out_size, level, tag, cause, detail_fmt, args);
    va_end(args);
    return n;
}

void vita_log_tagged(VitaLogLevel level,
                     VitaBottleneckTag tag,
                     const char *cause,
                     const char *detail_fmt, ...) {
    char line[640];
    va_list args;
    va_start(args, detail_fmt);
    format_tagged_v(line, sizeof(line), level, tag, cause, detail_fmt, args);
    va_end(args);
    emit_line(line);
}

void vita_log_info(const char *fmt, ...) {
    char body[512];
    char line[560];
    va_list args;
    va_start(args, fmt);
    vsnprintf(body, sizeof(body), fmt ? fmt : "", args);
    va_end(args);
    snprintf(line, sizeof(line), "[INFO] %s", body);
    emit_line(line);
}

bool vita_log_validate_tagged_line(const char *line) {
    if (!line || !*line) {
        return false;
    }
    const bool has_tag =
        strstr(line, "[CPU-bound]") != NULL ||
        strstr(line, "[GPU-bound]") != NULL ||
        strstr(line, "[VMEM-bound]") != NULL ||
        strstr(line, "[RAM-bound]") != NULL ||
        strstr(line, "[bandwidth-bound]") != NULL;
    if (!has_tag) {
        return false;
    }
    if (strstr(line, "cause=") == NULL) {
        return false;
    }
    if (strstr(line, "not-bound=") == NULL) {
        return false;
    }
    return true;
}
