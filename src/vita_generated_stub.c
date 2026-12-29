/* ROM-less strong sentinel definitions for full-engine link verification.
 *
 * Per upstream snesrecomp/runner/src/cpu_state.h:480-527, these 4 symbols are
 * plain strong externs (NEVER __attribute__((weak))) normally emitted into
 * private generated/snesrecomp/dispatch_v2.c from the user's legally owned ROM.
 *
 * Including this file ONLY in the ROM-less EngineStub verification build allows
 * compiling and linking the entire upstream DKC1Recomp + snesrecomp runtime
 * for arm-vita-eabi with zero ROM bytes or generated game code in the repo. */

#include "cpu_state.h"

#include <stddef.h>

const DispatchEntry g_dispatch_table[] = {
    { 0xFFFFFFu, { NULL, NULL, NULL, NULL }, 0u }
};
const unsigned g_dispatch_table_count = 0u;

const RamRoutineGuard g_ram_routine_guards[] = {
    { 0xFFFFFFFFu, 0u, 0u }
};
const unsigned g_ram_routine_guard_count = 0u;

/* Direct generated-code references from runner/dkc1_margin_proxy.c (used only
 * during live gameplay in full ROM builds; never invoked in EngineStub bring-up). */
RecompReturn CODE_B58052_M0X0(CpuState *cpu) {
    (void)cpu;
    return RECOMP_RETURN_NORMAL;
}

RecompReturn CODE_BF8087_M0X0(CpuState *cpu) {
    (void)cpu;
    return RECOMP_RETURN_NORMAL;
}
