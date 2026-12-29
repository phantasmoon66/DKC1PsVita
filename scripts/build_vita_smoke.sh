#!/usr/bin/env bash
# Build the ROM-less PlayStation Vita bring-up / smoke-test & benchmark VPK
# (and the full upstream EngineStub link-check VPK when DKC1Recomp is present).
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${1:-${ROOT_DIR}/build-vita-smoke}"

export VITASDK="${VITASDK:-/usr/local/vitasdk}"
export PATH="${VITASDK}/bin:${PATH}"

if [[ ! -f "${VITASDK}/share/vita.toolchain.cmake" ]]; then
    echo "ERROR: VitaSDK toolchain not found at ${VITASDK}/share/vita.toolchain.cmake" >&2
    exit 1
fi

cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" \
    -DCMAKE_TOOLCHAIN_FILE="${VITASDK}/share/vita.toolchain.cmake" \
    -DCMAKE_BUILD_TYPE=Release

cmake --build "${BUILD_DIR}" -j"$(nproc)"

echo ""
echo "=== ELF Static Footprint Report (vs 381 MiB RAM / 112 MiB VMEM budgets) ==="
arm-vita-eabi-size "${BUILD_DIR}/DKC1PsVita_Smoke"
if [[ -f "${BUILD_DIR}/DKC1PsVita_EngineStub" ]]; then
    arm-vita-eabi-size "${BUILD_DIR}/DKC1PsVita_EngineStub"
fi

echo ""
echo "=== VPK Archives Built ==="
ls -lh "${BUILD_DIR}"/*.vpk
