#!/usr/bin/env bash
# One-command full PlayStation Vita build pipeline supporting BOTH:
#   - Donkey Kong Country (USA v1.0)            -> DKC1PsVita.vpk    (16:9 widescreen, 60 Hz)
#   - Donkey Kong Country (Europe En,Fr,De v1.0) -> DKC1PsVita_EU.vpk (4:3 PAL, 5:6 50 Hz cadence)
#
# Usage:
#   ./scripts/build_vita_full.sh --rom /path/to/dkc1.sfc[.zip] \
#       [--gen-dir /path/to/generated_c] [--variant AUTO|USA|EU] \
#       [--recomp-root /path/to/DKC1Recomp] [--build-dir /tmp/build-vita-full]
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ROM_INPUT=""
RECOMP_ROOT=""
BUILD_DIR="${ROOT_DIR}/build-vita-full"
GEN_DIR=""
VARIANT="AUTO"
TMP_ROM_DIR=""

cleanup() {
    if [[ -n "${TMP_ROM_DIR}" && -d "${TMP_ROM_DIR}" ]]; then
        rm -rf "${TMP_ROM_DIR}"
    fi
}
trap cleanup EXIT

while [[ $# -gt 0 ]]; do
    case "$1" in
        --rom)         ROM_INPUT="$2"; shift 2 ;;
        --gen-dir)     GEN_DIR="$2"; shift 2 ;;
        --variant)     VARIANT="$2"; shift 2 ;;
        --recomp-root) RECOMP_ROOT="$2"; shift 2 ;;
        --build-dir)   BUILD_DIR="$2"; shift 2 ;;
        *)
            echo "Unknown option: $1" >&2
            echo "Usage: $0 [--rom /path/to/dkc1.sfc|.zip] [--gen-dir dir] [--variant AUTO|USA|EU] [--recomp-root dir] [--build-dir dir]" >&2
            exit 1
            ;;
    esac
done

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

USA_SHA="fa8cacf5bbfc39ee6bbaa557adf89133d60d42f6cf9e1db30d5a36a469f74d15"
EU_SHA="dde314fea056445685b97f9c8b554d2be81ea1fe6ace935934592464908d05fb"
ROM_PATH=""

if [[ -n "${ROM_INPUT}" ]]; then
    if [[ ! -f "${ROM_INPUT}" ]]; then
        echo "ERROR: ROM file not found: ${ROM_INPUT}" >&2
        exit 1
    fi

    # Extract .sfc/.smc from .zip into a private temporary directory (never inside repo)
    if [[ "${ROM_INPUT,,}" == *.zip ]]; then
        TMP_ROM_DIR="$(mktemp -d /tmp/dkc1-rom-extract.XXXXXX)"
        python3 - "${ROM_INPUT}" "${TMP_ROM_DIR}" <<'PY'
import os, sys, zipfile
zip_path, out_dir = sys.argv[1], sys.argv[2]
with zipfile.ZipFile(zip_path, "r") as zf:
    candidates = [n for n in zf.namelist() if n.lower().endswith((".sfc", ".smc"))]
    if not candidates:
        raise SystemExit("ERROR: No .sfc or .smc file found inside ZIP archive")
    data = zf.read(candidates[0])
    # Strip optional 512-byte copier header
    if len(data) % 1024 == 512:
        data = data[512:]
    with open(os.path.join(out_dir, "rom.sfc"), "wb") as out:
        out.write(data)
PY
        ROM_PATH="${TMP_ROM_DIR}/rom.sfc"
    else
        TMP_ROM_DIR="$(mktemp -d /tmp/dkc1-rom-norm.XXXXXX)"
        python3 - "${ROM_INPUT}" "${TMP_ROM_DIR}/rom.sfc" <<'PY'
import sys
with open(sys.argv[1], "rb") as f:
    data = f.read()
if len(data) % 1024 == 512:
    data = data[512:]
with open(sys.argv[2], "wb") as out:
    out.write(data)
PY
        ROM_PATH="${TMP_ROM_DIR}/rom.sfc"
    fi

    ACTUAL_SHA="$(sha256sum "${ROM_PATH}" | awk '{print $1}')"
    if [[ "${ACTUAL_SHA}" == "${USA_SHA}" ]]; then
        echo "Detected verified DKC1 USA v1.0 ROM (NTSC 60Hz, SHA-256 ${ACTUAL_SHA:0:16}...)"
        [[ "${VARIANT}" == "AUTO" ]] && VARIANT="USA"
    elif [[ "${ACTUAL_SHA}" == "${EU_SHA}" ]]; then
        echo "Detected verified DKC1 Europe (En,Fr,De) v1.0 ROM (PAL 50Hz, SHA-256 ${ACTUAL_SHA:0:16}...)"
        [[ "${VARIANT}" == "AUTO" ]] && VARIANT="EU"
    else
        echo "ERROR: Unsupported ROM SHA-256: ${ACTUAL_SHA}" >&2
        echo "  Expected USA v1.0:    ${USA_SHA}" >&2
        echo "  Expected Europe v1.0: ${EU_SHA}" >&2
        exit 1
    fi
fi

if [[ -z "${GEN_DIR}" ]]; then
    if [[ -z "${ROM_PATH}" ]]; then
        echo "ERROR: Provide either --rom /path/to/dkc1.sfc[.zip] or --gen-dir /path/to/generated_c" >&2
        exit 1
    fi
    GEN_DIR="${BUILD_DIR}/generated_snesrecomp"
    mkdir -p "${GEN_DIR}"
    if [[ "${VARIANT}" == "USA" ]]; then
        echo "[1/3] Generating USA v1.0 snesrecomp C sources into ${GEN_DIR}..."
        python3 "${RECOMP_ROOT}/scripts/generate_snesrecomp.py" \
            --rom "${ROM_PATH}" \
            --output-dir "${GEN_DIR}"
    else
        echo "[1/3] Generating Europe v1.0 vector-based snesrecomp C sources into ${GEN_DIR}..."
        python3 "${RECOMP_ROOT}/snesrecomp/tools/v2_emit.py" \
            --rom "${ROM_PATH}" \
            --config "${RECOMP_ROOT}/recomp/bank00.cfg" \
            --output-dir "${GEN_DIR}"
    fi
else
    echo "[1/3] Using pre-generated snesrecomp C sources from ${GEN_DIR} (variant=${VARIANT})..."
fi

export VITASDK="${VITASDK:-/usr/local/vitasdk}"
export PATH="${VITASDK}/bin:${PATH}"

echo "[2/3] Configuring & building PlayStation Vita VPK with VitaSDK..."
cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" \
    -DCMAKE_TOOLCHAIN_FILE="${VITASDK}/share/vita.toolchain.cmake" \
    -DCMAKE_BUILD_TYPE=Release \
    -DDKC1_RECOMP_ROOT="${RECOMP_ROOT}" \
    -DDKC1_SNESRECOMP_GEN_DIR="${GEN_DIR}" \
    -DDKC1_VITA_ROM_VARIANT="${VARIANT}"

cmake --build "${BUILD_DIR}" -j"$(nproc)"

echo "[3/3] Build complete!"
if [[ -f "${BUILD_DIR}/DKC1PsVita_EU" ]]; then
    arm-vita-eabi-size "${BUILD_DIR}/DKC1PsVita_EU"
    ls -lh "${BUILD_DIR}/DKC1PsVita_EU.vpk"
elif [[ -f "${BUILD_DIR}/DKC1PsVita" ]]; then
    arm-vita-eabi-size "${BUILD_DIR}/DKC1PsVita"
    ls -lh "${BUILD_DIR}/DKC1PsVita.vpk"
fi
echo ""
echo "Install the VPK via VitaShell and place your legally owned ROM at:"
echo "  ux0:data/DKC1PsVita/dkc1.sfc  (or ux0:data/DKC1PsVita/dkc1_eu.sfc)"
