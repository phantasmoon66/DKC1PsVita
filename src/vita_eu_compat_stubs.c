/* Compatibility stubs for Europe v1.0 (non-USA) generated builds.
 *
 * Upstream runner/dkc1_margin_proxy.c directly references two USA v1.0
 * widescreen sprite-margin functions (CODE_B58052_M0X0 and CODE_BF8087_M0X0).
 * When compiling EU v1.0 generated sources (which run in 4:3 native mode and
 * do not emit those USA-specific addresses), CMake links this file so the
 * full upstream DKC1Recomp engine links cleanly without modifying upstream. */

#include "cpu_state.h"

RecompReturn CODE_B58052_M0X0(CpuState *cpu) {
    (void)cpu;
    return RECOMP_RETURN_NORMAL;
}

RecompReturn CODE_BF8087_M0X0(CpuState *cpu) {
    (void)cpu;
    return RECOMP_RETURN_NORMAL;
}
