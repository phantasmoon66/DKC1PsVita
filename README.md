# DKC1PsVita

Native PlayStation Vita port of **Donkey Kong Country 1** based on upstream [`DKC1Recomp`](https://github.com/elliotttate/DKC1Recomp) (`snesrecomp`), engineered for **locked 60 FPS** display presentation at **stock 333 MHz CPU / 166 MHz GPU** clocks using native **`sceGxm`**, **ARM NEON SIMD**, **4-core CapUnlocker scheduling**, and **DMR memory expansion**.

> **Legal Notice:** This repository contains **zero** ROMs, pirated/cracked files, extracted game assets, or generated ROM C files (`generated/snesrecomp/*.c`). You must supply your own legally dumped, unmodified cartridge image at build time and at runtime (`ux0:data/DKC1PsVita/dkc1.sfc` or `ux0:data/DKC1PsVita/dkc1_eu.sfc`). See [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) for complete license attributions.

---

## Supported Retail ROMs (External, SHA-256 Verified)

| Region | Headerless Size | Verified SHA-256 | Native Aspect | Game Pacing | Notes |
|---|---:|---|---|---|---|
| **USA v1.0 (NTSC)** | 4,194,304 B (4 MiB) | `fa8cacf5bbfc39ee6bbaa557adf89133d60d42f6cf9e1db30d5a36a469f74d15` | **16:9 widescreen (`342×224`)** & 4:3 (`256×224`) | **60 Hz (1:1)** | Full upstream AOT recompilation + widescreen adapters (recommended for locked 60 FPS @ stock 333/166 MHz). |
| **Europe (En,Fr,De) v1.0 (PAL)** | 4,194,304 B (4 MiB) | `dde314fea056445685b97f9c8b554d2be81ea1fe6ace935934592464908d05fb` | **4:3 native (`256×224`)** default | **50 Hz PAL (5:6 cadence)** on locked 60 Hz display (`Select+Right` toggles 60 Hz) | Dynamic NMI vector (`$00:A962`), PAL `STAT78` (`0x13`) bypass, non-invasive build-dir upstream patches. |

*(Optional 512-byte copier headers are automatically detected and stripped.)*

---

## Architecture & Engineering Targets

| Subsystem | Design & Budget |
|---|---|
| **Frame Rate & Pacing** | Display strictly locked to **60 FPS** (every vblank on Vita's 59.94 Hz display via `sceDisplaySetFrameBuf(..., SCE_DISPLAY_SETBUF_NEXTFRAME)` + `sceDisplayWaitVblankStart()`), with clamped delta time (`vita_timing.c`) and a **5:6 PAL cadence accumulator** for exact 50.00 Hz Europe PAL game speed on the locked 60 Hz display. |
| **Clocks** | Targets **stock 333 MHz CPU / 166 MHz GPU**. Clock frequencies are queried **read-only** via `scePowerGet*ClockFrequency()` and logged at boot; **no overclock is ever forced**. |
| **Memory** | Peak footprint stays well under **381 MiB RAM** and **112 MiB VMEM**. Probes **DMR** (`sceAppMgrGrowMemory`) early at boot with graceful fallback to standard heap if absent. Tracks peak RAM & 256 KiB-aligned CDRAM VMEM (`vita_memory.c`). |
| **CPU (4 Cores)** | Safely probes Core 3 (`SCE_KERNEL_CPU_MASK_SYSTEM`) at boot for **CapUnlocker**, falling back cleanly to 3 cores (`USER_0..2`) if absent. Balances work across Core 0 (game/present), Cores 1–2 (parallel scanline conversion/rendering), and Core 3 (48 kHz audio/I/O), reporting 1-second per-core load (`vita_cpu.c`). |
| **Rendering (`sceGxm`)** | Native **single-scene TBDR** `sceGxm` pipeline (`vita_gxm.c`, no `vitaGL` runtime, no GPL-3 `vkvita`): triple-buffered 960×544 CDRAM color surfaces (~6.75 MiB VMEM), triple-buffered 512×256 linear `X8U8U8U8_1RGB` source textures (~1.5 MiB VMEM), zero depth/stencil buffer, zero mid-scene tile flushes. |
| **Shaders & Scaling** | Deliberate Cg shader precision (`shaders/dkc1_present_{v,f}.cg`): `highp` vertex coords & Sharp Bilinear UV math, `mediump` scale scalars, `lowp` (`fixed4`) SNES color output. Supports **Sharp Bilinear** (default), **Linear**, and **Nearest** scaling plus **16:9 (`342×224`)** and **4:3 (`256×224`)**. Compiled & cached to `ux0:data/DKC1PsVita/shaders/*.gxp` via `vitaShaRK`, with optional LGPL-3.0 embedded blit fallback for Nearest/Linear if `libshacccg.suprx` is absent. Toksvig normal-map specular AA is intentionally omitted (not applicable to 2D framebuffer presentation). |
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

### 3. Full Playable VPK (USA v1.0 or Europe v1.0)
1. Clone upstream `DKC1Recomp` (including its `snesrecomp` submodule):
   ```bash
   git clone --recursive https://github.com/elliotttate/DKC1Recomp.git third_party/DKC1Recomp
   ```
2. Run the one-command build pipeline pointing at your legally dumped `.sfc` or `.zip` (region auto-detected by SHA-256):
   ```bash
   ./scripts/build_vita_full.sh --rom /path/to/dkc1.sfc
   # Or with pre-generated snesrecomp C sources:
   ./scripts/build_vita_full.sh --gen-dir /path/to/generated --variant EU --build-dir /tmp/dkc1-eu-build
   ```
3. Install the resulting `DKC1PsVita.vpk` (USA) or `DKC1PsVita_EU.vpk` (Europe) via VitaShell, and copy your legally owned `.sfc` ROM to:
   ```
   ux0:data/DKC1PsVita/dkc1.sfc
   ```
   *(Europe builds also accept `ux0:data/DKC1PsVita/dkc1_eu.sfc`.)*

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
| `Select + Right` | Toggle **50 Hz PAL (5:6 cadence)** / **60 Hz (1:1)** pacing |
| `Select + L` | Save static **PNG** capture to `ux0:data/DKC1PsVita/captures/` |
| `Select + R` | Save static **RAW** capture to `ux0:data/DKC1PsVita/captures/` |
| `Select + Down` | Start / stop animated **GIF89a + frame-burst** motion capture |
| `Select + Up` | Re-run live **ARM NEON vs scalar** benchmark |
| `Start + Select + L + R` | Clean exit (flushes SRAM & telemetry logs) |

---

## Verification Scope (Linux Host vs. Real PS Vita Hardware)

- **Verified on Linux CI/host:** VitaSDK `arm-vita-eabi` cross-compilation, linking, SELF/VPK packaging (Smoke, EngineStub, and full EU v1.0 VPK), LiveArea 8-bit indexed PNG validation, ELF static RAM footprint (`arm-vita-eabi-size`), and host unit tests (60 FPS delta-time + 5:6 PAL cadence, NEON/scalar bit-equivalence, bottleneck tags, SPSC audio ring & <1 ms budget math, PNG/RAW/GIF89a/burst captures, dual USA/EU SHA-256 + NMI + PAL STAT78 verification, viewport geometry, media policy).
- **Requires real PS Vita hardware (or Vita3K) testing:** Actual 59.94 Hz OLED/LCD vblank pacing at stock 333/166 MHz, `vitaShaRK` first-boot `libshacccg.suprx` shader compilation & `.gxp` caching, live DMR `sceAppMgrGrowMemory` + CapUnlocker Core 3 measurements, real ARM Cortex-A9 NEON speedup ratios, and hardware `SceAudioOut` / `SceAvPlayer` playback.