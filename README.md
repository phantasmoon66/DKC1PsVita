# DKC1PsVita

Native PlayStation Vita port of **Donkey Kong Country 1** based on upstream [`DKC1Recomp`](https://github.com/elliotttate/DKC1Recomp) (`snesrecomp`), engineered for **locked 60 FPS** at **stock 333 MHz CPU / 166 MHz GPU** clocks using native **`sceGxm`**, **ARM NEON SIMD**, **4-core CapUnlocker scheduling**, and **DMR memory expansion**.

> **Legal Notice:** This repository contains **zero** ROMs, pirated/cracked files, extracted game assets, or generated ROM C files (`generated/snesrecomp/*.c`). You must supply your own legally dumped, unmodified Donkey Kong Country (USA, v1.0) cartridge image (`dkc1.sfc`, SHA-256 `fa8cacf5bbfc39ee6bbaa557adf89133d60d42f6cf9e1db30d5a36a469f74d15`). See [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) for complete license attributions.

---

## Architecture & Engineering Targets

| Subsystem | Design & Budget |
|---|---|
| **Frame Rate & Pacing** | Locked **60 FPS** cap paced to every vblank on the Vita's 59.94 Hz display (`sceDisplaySetFrameBuf(..., SCE_DISPLAY_SETBUF_NEXTFRAME)` + `sceDisplayWaitVblankStart()`), with clamped delta time (`vita_timing.c`) for all time-dependent systems. |
| **Clocks** | Targets **stock 333 MHz CPU / 166 MHz GPU**. Clock frequencies are queried **read-only** via `scePowerGet*ClockFrequency()` and logged at boot; **no overclock is ever forced**. |
| **Memory** | Peak footprint stays well under **381 MiB RAM** and **112 MiB VMEM**. Probes **DMR** (`sceAppMgrGrowMemory`) early at boot with graceful fallback to standard heap if absent. Tracks peak RAM & 256 KiB-aligned CDRAM VMEM (`vita_memory.c`). |
| **CPU (4 Cores)** | Safely probes Core 3 (`SCE_KERNEL_CPU_MASK_SYSTEM`) at boot for **CapUnlocker**, falling back cleanly to 3 cores (`USER_0..2`) if absent. Balances work across Core 0 (game/present), Cores 1–2 (parallel scanline conversion/rendering), and Core 3 (48 kHz audio/I/O), reporting 1-second per-core load (`vita_cpu.c`). |
| **Rendering (`sceGxm`)** | Native **single-scene TBDR** `sceGxm` pipeline (`vita_gxm.c`, no `vitaGL` runtime, no GPL-3 `vkvita`): triple-buffered 960×544 CDRAM color surfaces (~6.75 MiB VMEM), triple-buffered 512×256 linear `X8U8U8U8_1RGB` source textures (~1.5 MiB VMEM), zero depth/stencil buffer, zero mid-scene tile flushes. |
| **Shaders & Scaling** | Deliberate Cg shader precision (`shaders/dkc1_present_{v,f}.cg`): `highp` vertex coords & Sharp Bilinear UV math, `mediump` scale scalars, `lowp` (`fixed4`) SNES color output. Supports **Sharp Bilinear** (default), **Linear**, and **Nearest** scaling plus **16:9 widescreen (`342×224`)** and **4:3 (`256×224`)**. Compiled & cached to `ux0:data/DKC1PsVita/shaders/*.gxp` via `vitaShaRK`, with optional LGPL-3.0 embedded blit fallback for Nearest/Linear if `libshacccg.suprx` is absent. Toksvig normal-map specular AA is intentionally omitted (not applicable to 2D framebuffer presentation). |
| **ARM NEON SIMD** | Hand-written `<arm_neon.h>` kernels (`vita_neon.c`) with bit-exact scalar fallbacks and an automated before/after benchmark harness (`vita_bench.c`): PPU brightness + BGRX pack, RGBA→BGRX swizzle, RGB565→BGRX, stereo `int16` gain/saturating mix, and 32040→48000 Hz stereo linear resampling. |
| **Audio & Media** | Lock-free C11 atomic SPSC ring buffer feeding `SceAudioOut` MAIN @ **48000 Hz stereo** on Core 3 (or Core 2 fallback), strictly timed against a **< 1 ms (1000 µs) per-frame** budget (`vita_audio.c`). Hardware **H.264 + AAC** (`SceAvPlayer`) and **SceAudiodec** policy (`vita_media.c`) reserves software decode solely for simultaneous secondary streams. |
| **Diagnostics & Captures** | Every performance and error log line includes a bracketed bottleneck tag (`[CPU-bound]`, `[GPU-bound]`, `[VMEM-bound]`, `[RAM-bound]`, or `[bandwidth-bound]`), cause, and `not-bound=...` list (`ux0:data/DKC1PsVita/logs/dkc1_vita.log`). Self-contained **PNG**, **RAW**, animated **GIF89a**, and **frame-burst** capture writers save to `ux0:data/DKC1PsVita/captures/` with zero `libpng`/`libz` dependency. |

---

## Quick Start: Building

### Prerequisites
- [VitaSDK](https://vitasdk.org/) installed at `/usr/local/vitasdk` (`export VITASDK=/usr/local/vitasdk; export PATH="$VITASDK/bin:$PATH"`)
- CMake ≥ 3.20, Python 3, standard C11 host compiler (`gcc` / `clang`)

### 1. Host Unit Tests & NEON/Scalar Benchmark Harness
```bash
./scripts/build_host_tests.sh
```

### 2. ROM-less Bring-Up / Smoke-Test & Benchmark `.vpk`
Builds `DKC1PsVita_Smoke.vpk` (and `DKC1PsVita_EngineStub.vpk` if upstream `DKC1Recomp` is detected):
```bash
./scripts/build_vita_smoke.sh
```

### 3. Full Playable `DKC1PsVita.vpk` (With Your Legally Owned ROM)
1. Clone upstream `DKC1Recomp` (including its `snesrecomp` submodule):
   ```bash
   git clone --recursive https://github.com/elliotttate/DKC1Recomp.git third_party/DKC1Recomp
   ```
2. Run the one-command build pipeline pointing at your legally dumped DKC1 USA v1.0 `.sfc`:
   ```bash
   ./scripts/build_vita_full.sh --rom /path/to/dkc1.sfc
   ```
3. Install `build-vita-full/DKC1PsVita.vpk` on your PS Vita via VitaShell, and copy your legally owned ROM to:
   ```
   ux0:data/DKC1PsVita/dkc1.sfc
   ```

---

## Controls (PS Vita)

| Vita Input | SNES / System Action |
|---|---|
| D-Pad / Left Stick | D-Pad |
| Cross (`×`) | B (Jump) |
| Square (`□`) | Y (Run / Roll) |
| Circle (`○`) | A (Tag) |
| Triangle (`△`) | X |
| `L` / `R` | L / R |
| `Select + △` | Toggle **16:9 widescreen (`342×224`)** / **4:3 (`256×224`)** |
| `Select + □` | Cycle scaling filter (**Sharp Bilinear** / **Linear** / **Nearest**) |
| `Select + L` | Save static **PNG** capture to `ux0:data/DKC1PsVita/captures/` |
| `Select + R` | Save static **RAW** capture to `ux0:data/DKC1PsVita/captures/` |
| `Select + Down` | Start / stop animated **GIF89a + frame-burst** motion capture |
| `Select + Up` | Re-run live **ARM NEON vs scalar** benchmark |
| `Start + Select + L + R` | Clean exit (flushes SRAM & telemetry logs) |

---

## Verification Scope (Linux Host vs. Real PS Vita Hardware)

- **Verified on Linux CI/host:** VitaSDK `arm-vita-eabi` cross-compilation, linking, SELF/VPK packaging, LiveArea 8-bit indexed PNG validation, ELF static RAM footprint (`arm-vita-eabi-size`), and host unit tests (60 FPS delta-time pacing, NEON/scalar bit-equivalence, bottleneck tag formatting, SPSC audio ring & <1 ms budget math, PNG/RAW/GIF89a/burst capture output, SHA-256 ROM verification, viewport geometry, media policy).
- **Requires real PS Vita hardware (or Vita3K) testing:** Actual 59.94 Hz OLED/LCD vblank pacing at stock 333/166 MHz, `vitaShaRK` first-boot `libshacccg.suprx` shader compilation & `.gxp` caching, live DMR `sceAppMgrGrowMemory` + CapUnlocker Core 3 measurements, real ARM Cortex-A9 NEON speedup ratios, and hardware `SceAudioOut` / `SceAvPlayer` playback.