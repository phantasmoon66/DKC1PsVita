#!/usr/bin/env bash
# One-command full PlayStation Vita build pipeline using the user's legally owned
# Donkey Kong Country 1 (USA v1.0) ROM.
#
# Usage:
#   ./scripts/build_vita_full.sh --rom /path/to/dkc1.sfc [--recomp-root /path/to/DKC1Recomp]
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ROM_PATH=""
RECOMP_ROOT=""
BUILD_DIR="${ROOT_DIR}/build-vita-full"
GEN_DIR="${ROOT_DIR}/generated/snesrecomp"

while [[ $# -gt 0 ]]; do
    case "$1" in
        --rom)         ROM_PATH="$2"; shift 2 ;;
        --recomp-root) RECOMP_ROOT="$2"; shift 2 ;;
        --build-dir)   BUILD_DIR="$2"; shift 2 ;;
        *)
            echo "Unknown option: $1" >&2
            echo "Usage: $0 --rom /path/to/dkc1.sfc [--recomp-root /path/to/DKC1Recomp] [--build-dir dir]" >&2
            exit 1
            ;;
    esac
done

if [[ -z "${ROM_PATH}" || ! -f "${ROM_PATH}" ]]; then
    echo "ERROR: Please provide your legally owned DKC1 USA v1.0 ROM via --rom /path/to/dkc1.sfc" >&2
    exit 1
fi

if [[ -z "${RECOMP_ROOT}" ]]; then
    if [[ -d "${ROOT_DIR}/third_party/DKC1Recomp" ]]; then
        RECOMP_ROOT="${ROOT_DIR}/third_party/DKC1Recomp"
    elif [[ -d "/home/antigravity/vita-tools/DKC1Recomp" ]]; then
        RECOMP_ROOT="/home/antigravity/vita-tools/DKC1Recomp"
    else
        echo "ERROR: Upstream DKC1Recomp not found. Clone it with:" >&2
        echo "  git clone --recursive https://github.com/elliotttate/DKC1Recomp.git third_party/DKC1Recomp" >&2
        exit 1
    fi
fi

export VITASDK="${VITASDK:-/usr/local/vitasdk}"
export PATH="${VITASDK}/bin:${PATH}"

echo "[1/3] Generating private snesrecomp C sources into ${GEN_DIR} (gitignored)..."
mkdir -p "${GEN_DIR}"
python3 "${RECOMP_ROOT}/scripts/generate_snesrecomp.py" \
    --rom "${ROM_PATH}" \
    --output-dir "${GEN_DIR}"

echo "[2/3] Configuring & building full DKC1PsVita.vpk with VitaSDK..."
cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" \
    -DCMAKE_TOOLCHAIN_FILE="${VITASDK}/share/vita.toolchain.cmake" \
    -DCMAKE_BUILD_TYPE=Release \
    -DDKC1_RECOMP_ROOT="${RECOMP_ROOT}" \
    -DDKC1_SNESRECOMP_GEN_DIR="${GEN_DIR}"

cmake --build "${BUILD_DIR}" -j"$(nproc)"

echo "[3/3] Build complete!"
arm-vita-eabi-size "${BUILD_DIR}/DKC1PsVita"
ls -lh "${BUILD_DIR}/DKC1PsVita.vpk"
echo ""
echo "Copy ${BUILD_DIR}/DKC1PsVita.vpk to your PS Vita, install via VitaShell, and"
echo "place your legally owned dkc1.sfc at ux0:data/DKC1PsVita/dkc1.sfc."
