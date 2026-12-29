# Third-Party Notices & Legal Compliance

## Strict Content & Legal Boundary

**DKC1PsVita** does **not** contain, bundle, or distribute any Donkey Kong Country
ROM (`*.sfc` / `*.smc`), pirated or cracked files, extracted game assets,
private save states, audio rips, or generated ROM-derived C sources
(`generated/snesrecomp/*.c`). Users must supply their own legally dumped,
unmodified Donkey Kong Country (USA, Rev 0 / v1.0) cartridge image at build time
(for code generation) and at runtime (`ux0:data/DKC1PsVita/dkc1.sfc`, verified
against SHA-256 `fa8cacf5bbfc39ee6bbaa557adf89133d60d42f6cf9e1db30d5a36a469f74d15`).

Donkey Kong Country, Nintendo, Rare, PlayStation, and PlayStation Vita are
trademarks of their respective owners. This is an unofficial, noncommercial
fan preservation and porting project.

---

## Component Licenses & Provenance

### 1. DKC1PsVita Host & PlayStation Vita Runtime (MIT)
All native PlayStation Vita host code (`src/`, `shaders/`, `scripts/`, `tests/`,
`CMakeLists.txt`) is licensed under the MIT License (see `LICENSE`).

### 2. DKC1Recomp Upstream Project (MIT)
- Source: https://github.com/elliotttate/DKC1Recomp
- License: MIT License (Copyright (c) 2026 DKC1Recomp contributors)
- Portions of upstream host & shader math (Sharp Bilinear scaling model,
  audio drift model, input/refresh design) derive from MIT-licensed
  DKC2Recomp (Copyright (c) 2026 DKC2 Port contributors).

### 3. `snesrecomp` Runtime & Recompiler (PolyForm Noncommercial 1.0.0)
- `snesrecomp` is consumed as an upstream engine dependency via `DKC1Recomp`.
- License: **PolyForm Noncommercial License 1.0.0** (see upstream
  `snesrecomp/LICENSE` and `snesrecomp/THIRD_PARTY_ATTRIBUTION.md`).
- Includes the ISC-licensed Hitachi HG51B S169 (Cx4) core from ares.

### 4. Disassembly Structural Metadata Notice (GPL-3 Provenance)
- Upstream `DKC1Recomp/recomp/*.cfg` structural metadata derives from the
  GPL-3 Yoshifanatic1 Donkey Kong Country 1 disassembly (and optional Baby Kong
  metadata from the GPL-3 H4v0c21 DKC3 disassembly). No disassembly source,
  comments, ROM bytes, or ROM-derived assembly are copied into this repository.

### 5. `vitaShaRK` Runtime Cg-to-GXP Shader Compiler (LGPL-3.0, Optional)
- Source: https://github.com/Rinnegatamante/vitaShaRK
- Copyright 2017–2020 Rinnegatamante
- License: **GNU Lesser General Public License v3.0 (LGPL-3.0)**
- Linked ONLY when CMake option `VITA_USE_SHARK=ON` (default `ON` for runtime
  compilation of `shaders/dkc1_present_{v,f}.cg` with persistent `.gxp` caching
  in `ux0:data/DKC1PsVita/shaders/`). May be disabled with `-DVITA_USE_SHARK=OFF`
  when supplying precompiled `.gxp` files in `app0:shaders/` or `ux0:data/DKC1PsVita/shaders/`.

### 6. Precompiled Blit Fallback Shaders from `vitaGL` (LGPL-3.0, Optional)
- Source: `vitaGL/source/shaders/precompiled_blit_{v,f}.h`
  (https://github.com/Rinnegatamante/vitaGL)
- License: **GNU Lesser General Public License v3.0 (LGPL-3.0)**
- Included in `src/vita_gxm_fallback_shaders.h` ONLY when CMake option
  `VITA_EMBED_FALLBACK_SHADERS=ON` so that Nearest and Linear presentation still
  function gracefully if neither cached `.gxp` shaders nor `libshacccg.suprx`
  are present on the user's PS Vita. May be disabled with
  `-DVITA_EMBED_FALLBACK_SHADERS=OFF`.

### 7. Explicit Non-Use of GPL-3 `vkvita`
- This project uses **native `sceGxm`** directly and does **NOT** link or depend
  on GPL-3 `vkvita` or `libvitaGL.a`.

### 8. Optional User-Installed PlayStation Vita Plugins (External, Not Bundled)
- **DMR (Dynamic Memory Reallocator)** — probed at runtime via
  `sceAppMgrGrowMemory()` to expand MAIN RAM up to 381 MiB, with graceful
  fallback when not installed.
- **CapUnlocker** — probed at boot by testing a lightweight thread on
  `SCE_KERNEL_CPU_MASK_SYSTEM` (Core 3), with graceful fallback to 3 user cores
  when not installed.

---

## DKC2Recomp MIT Notice (Preserved per Upstream)

MIT License

Copyright (c) 2026 DKC2 Port contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
