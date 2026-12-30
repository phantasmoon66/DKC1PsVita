#!/usr/bin/env python3
"""Non-invasive build-dir patcher for dual USA v1.0 + Europe v1.0 compatibility.

Copies ONLY the 2 upstream files requiring runtime region adaptation:
  1. runner/dkc1_game.c
     - Reads native NMI vector dynamically from g_snes->cart->rom[0xFFEA..0xFFEB]
       ($00:A968 for USA v1.0, $00:A962 for Europe v1.0).
     - Guards the 4 hardcoded USA-only pre-opcode hooks ($80:9EC4, $80:9ED6,
       $80:C56E, $80:C57D) so they install ONLY when ROM region == 0x01 (USA).
  2. snesrecomp/runner/src/snes/ppu.c
     - Sets PPU STAT78 ($213F) bit 4 (0x13) when ROM HiROM region byte (0xFFD9)
       is PAL (0x02..0x0C), bypassing the PAL/NTSC region lock screen while
       keeping 0x03 for NTSC USA v1.0.

The upstream checkout (DKC1_RECOMP_ROOT) is NEVER modified. Fails loudly with
non-zero exit status if expected upstream anchor lines are missing.
"""

import os
import sys


def patch_dkc1_game(src_path: str, dst_path: str) -> None:
    with open(src_path, "r", encoding="utf-8") as f:
        text = f.read()

    # 1. Add dynamic NMI vector + USA-region helpers right after kDkc1NmiPc enum
    enum_anchor = (
        "enum {\n"
        "  /* DKC1 USA v1.0 vectors: reset $80:8000, native NMI $80:A968 (the runtime's\n"
        "   * pc24 convention folds the system banks to bank 00). */\n"
        "  kDkc1ResetPc = 0x008000,\n"
        "  kDkc1NmiPc = 0x00A968,\n"
        "};"
    )
    enum_replacement = (
        enum_anchor
        + "\n\n"
        + "static uint32_t Dkc1ResolveNmiPc(void) {\n"
        + "  if (g_snes && g_snes->cart && g_snes->cart->rom && g_snes->cart->romSize >= 0x10000u) {\n"
        + "    uint32_t vec = (uint32_t)g_snes->cart->rom[0xFFEAu] |\n"
        + "                   ((uint32_t)g_snes->cart->rom[0xFFEBu] << 8);\n"
        + "    if (vec >= 0x8000u) return vec;\n"
        + "  }\n"
        + "  return kDkc1NmiPc;\n"
        + "}\n\n"
        + "static bool Dkc1IsUsaNtscRom(void) {\n"
        + "  if (g_snes && g_snes->cart && g_snes->cart->rom && g_snes->cart->romSize >= 0x10000u) {\n"
        + "    return g_snes->cart->rom[0xFFD9u] == 0x01u;\n"
        + "  }\n"
        + "  return true;\n"
        + "}"
    )
    assert enum_anchor in text, f"Expected kDkc1NmiPc anchor not found in {src_path}"
    text = text.replace(enum_anchor, enum_replacement, 1)

    # 2. Guard the 4 hardcoded USA-only pre-opcode hooks
    hooks_anchor = (
        "  interp_bridge_set_pre_opcode_hook(0x809ec4u,\n"
        "                                    Dkc1InterpreterInitialBackstep);\n"
        "  interp_bridge_set_pre_opcode_hook(0x809ed6u,\n"
        "                                    Dkc1InterpreterInitialColumnCount);\n"
        "  interp_bridge_set_pre_opcode_hook(0x80c56eu,\n"
        "                                    Dkc1InterpreterInitialBackstep);\n"
        "  interp_bridge_set_pre_opcode_hook(0x80c57du,\n"
        "                                    Dkc1InterpreterInitialColumnCount);"
    )
    hooks_replacement = (
        "  if (Dkc1IsUsaNtscRom()) {\n"
        "    interp_bridge_set_pre_opcode_hook(0x809ec4u,\n"
        "                                      Dkc1InterpreterInitialBackstep);\n"
        "    interp_bridge_set_pre_opcode_hook(0x809ed6u,\n"
        "                                      Dkc1InterpreterInitialColumnCount);\n"
        "    interp_bridge_set_pre_opcode_hook(0x80c56eu,\n"
        "                                      Dkc1InterpreterInitialBackstep);\n"
        "    interp_bridge_set_pre_opcode_hook(0x80c57du,\n"
        "                                      Dkc1InterpreterInitialColumnCount);\n"
        "  }"
    )
    assert hooks_anchor in text, f"Expected pre-opcode hooks anchor not found in {src_path}"
    text = text.replace(hooks_anchor, hooks_replacement, 1)

    # 3. Replace hardcoded kDkc1NmiPc dispatch with dynamic Dkc1ResolveNmiPc()
    nmi_anchor = "        interp_bridge_run_until_quiescent(&g_cpu, kDkc1NmiPc);"
    nmi_replacement = "        interp_bridge_run_until_quiescent(&g_cpu, Dkc1ResolveNmiPc());"
    assert nmi_anchor in text, f"Expected NMI dispatch anchor not found in {src_path}"
    text = text.replace(nmi_anchor, nmi_replacement, 1)

    os.makedirs(os.path.dirname(dst_path), exist_ok=True)
    with open(dst_path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def patch_ppu(src_path: str, dst_path: str) -> None:
    with open(src_path, "r", encoding="utf-8") as f:
        text = f.read()

    # Preserve line endings cleanly by normalizing to \n
    text = text.replace("\r\n", "\n")

    # Adjust relative include so patched copy compiles from build dir against include paths
    inc_anchor = '#include "../debug_server.h"'
    assert inc_anchor in text, f"Expected debug_server include not found in {src_path}"
    text = text.replace(inc_anchor, '#include "debug_server.h"', 1)

    stat78_anchor = "      uint8_t val = 0x3; // ppu2 version (4 bit), bit 4: ntsc/pal"
    stat78_replacement = (
        "      uint8_t val = 0x3; // ppu2 version (4 bit), bit 4: ntsc/pal\n"
        "      if (g_snes && g_snes->cart && g_snes->cart->rom && g_snes->cart->romSize >= 0x10000u) {\n"
        "        uint8_t region = g_snes->cart->rom[0xFFD9u];\n"
        "        if (region >= 0x02u && region <= 0x0Cu) val |= 0x10u; /* PAL STAT78 = 0x13 */\n"
        "      }"
    )
    assert stat78_anchor in text, f"Expected STAT78 anchor not found in {src_path}"
    text = text.replace(stat78_anchor, stat78_replacement, 1)

    os.makedirs(os.path.dirname(dst_path), exist_ok=True)
    with open(dst_path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def main() -> int:
    if len(sys.argv) != 3:
        print(f"Usage: {sys.argv[0]} <DKC1_RECOMP_ROOT> <OUT_DIR>", file=sys.stderr)
        return 2
    recomp_root, out_dir = sys.argv[1], sys.argv[2]
    patch_dkc1_game(
        os.path.join(recomp_root, "runner", "dkc1_game.c"),
        os.path.join(out_dir, "dkc1_game.c"),
    )
    patch_ppu(
        os.path.join(recomp_root, "snesrecomp", "runner", "src", "snes", "ppu.c"),
        os.path.join(out_dir, "ppu.c"),
    )
    print(f"Prepared dual-region USA/EU upstream copies in {out_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
