#include "vita_bench.h"
#include "vita_log.h"

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    uint32_t iters = 100u;
    if (argc > 1) {
        int parsed = atoi(argv[1]);
        if (parsed > 0) iters = (uint32_t)parsed;
    }

    vita_log_init(NULL);
    VitaBenchReport rep;
    bool ok = vita_bench_run_all(iters, &rep);
    vita_log_shutdown();

    printf("Benchmark summary (%u iters, backend=%s): %s\n",
           iters,
           rep.ppu_brightness_bgrx.neon_compiled ? "ARM_NEON" : "host_scalar_fallback",
           ok ? "ALL BIT-EXACT PASS" : "MISMATCH FAILURE");
    return ok ? 0 : 1;
}
