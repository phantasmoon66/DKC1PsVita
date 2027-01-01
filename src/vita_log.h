#ifndef DKC1_VITA_LOG_H
#define DKC1_VITA_LOG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Mandatory bottleneck classification for every performance or error log line. */
typedef enum VitaBottleneckTag {
    VITA_BOTTLENECK_CPU = 0,
    VITA_BOTTLENECK_GPU,
    VITA_BOTTLENECK_VMEM,
    VITA_BOTTLENECK_RAM,
    VITA_BOTTLENECK_BANDWIDTH
} VitaBottleneckTag;

typedef enum VitaLogLevel {
    VITA_LOG_INFO = 0,
    VITA_LOG_PERF,
    VITA_LOG_WARN,
    VITA_LOG_ERROR
} VitaLogLevel;

void vita_log_init(const char *log_file_path);
void vita_log_shutdown(void);
void vita_log_sync(void);

const char *vita_bottleneck_tag_str(VitaBottleneckTag tag);
const char *vita_bottleneck_not_bound_str(VitaBottleneckTag tag);

/* Formats a bottleneck-tagged log line into out_buf (host-testable).
 * Every PERF/WARN/ERROR line contains one of:
 *   [CPU-bound], [GPU-bound], [VMEM-bound], [RAM-bound], [bandwidth-bound]
 * followed by `cause=<cause>` and `not-bound=<remaining categories>`.
 */
int vita_log_format_tagged(char *out_buf, size_t out_size,
                           VitaLogLevel level,
                           VitaBottleneckTag tag,
                           const char *cause,
                           const char *detail_fmt, ...);

/* Logs a performance, warning, or error event with mandatory bottleneck tag. */
void vita_log_tagged(VitaLogLevel level,
                     VitaBottleneckTag tag,
                     const char *cause,
                     const char *detail_fmt, ...);

/* Informational boot/status message (non-perf/non-error). */
void vita_log_info(const char *fmt, ...);

/* Validates that a performance or error line obeys the bracketed bottleneck
 * tag + cause + not-bound contract (used by automated host tests). */
bool vita_log_validate_tagged_line(const char *line);

#endif /* DKC1_VITA_LOG_H */
