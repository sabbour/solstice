#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"

BUILD_DIR="${REPO_ROOT}/build/linux-x64-release"
OUTPUT_DIR="${REPO_ROOT}/release"
LABEL=""

usage() {
    echo "Usage: $0 [--build-dir <dir>] [--output-dir <dir>] [--label <label>]" >&2
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --build-dir)
            [[ $# -ge 2 ]] || { usage; exit 1; }
            BUILD_DIR="$2"
            shift 2
            ;;
        --output-dir)
            [[ $# -ge 2 ]] || { usage; exit 1; }
            OUTPUT_DIR="$2"
            shift 2
            ;;
        --label)
            [[ $# -ge 2 ]] || { usage; exit 1; }
            LABEL="$2"
            shift 2
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "Unknown option: $1" >&2
            usage
            exit 1
            ;;
    esac
done

if [[ -z "${LABEL}" ]]; then
    LABEL="$(python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))["version"])' "${REPO_ROOT}/package.json")"
fi

if [[ -z "${LABEL}" ]]; then
    echo "Cannot determine package label." >&2
    exit 1
fi

APP_DIR="${BUILD_DIR}/src/app/Solstice_artefacts/Release"
APP_BIN="${APP_DIR}/Solstice"
ONNX_SO="${APP_DIR}/libonnxruntime.so.1.32.0"
ONNX_SONAME="${APP_DIR}/libonnxruntime.so.1"
ONNX_LINK="${APP_DIR}/libonnxruntime.so"
PRISM_DIR="${APP_DIR}/prism"
VST3_BUNDLE="${BUILD_DIR}/src/plugin/SolsticeVST3_artefacts/Release/VST3/Solstice.vst3"
VST3_SO="${VST3_BUNDLE}/Contents/x86_64-linux/Solstice.so"
LICENSE_FILE="${REPO_ROOT}/LICENSE"

[[ -f "${APP_BIN}" ]] || { echo "Missing Solstice binary: ${APP_BIN}" >&2; exit 1; }
[[ -f "${ONNX_SO}" ]] || { echo "Missing ONNX Runtime library: ${ONNX_SO}" >&2; exit 1; }
[[ -e "${ONNX_SONAME}" ]] || { echo "Missing ONNX Runtime SONAME symlink: ${ONNX_SONAME}" >&2; exit 1; }
[[ -e "${ONNX_LINK}" ]] || { echo "Missing ONNX Runtime symlink: ${ONNX_LINK}" >&2; exit 1; }
[[ -d "${PRISM_DIR}" ]] || { echo "Missing PRISM directory: ${PRISM_DIR}" >&2; exit 1; }
[[ -f "${PRISM_DIR}/model.onnx" ]] || { echo "Missing PRISM model: ${PRISM_DIR}/model.onnx" >&2; exit 1; }
[[ -f "${PRISM_DIR}/muscriptor_worker.py" ]] || { echo "Missing PRISM worker: ${PRISM_DIR}/muscriptor_worker.py" >&2; exit 1; }
[[ -f "${VST3_SO}" ]] || { echo "Missing VST3 binary: ${VST3_SO}" >&2; exit 1; }
[[ -f "${LICENSE_FILE}" ]] || { echo "Missing license file: ${LICENSE_FILE}" >&2; exit 1; }

# Verify ELF magic bytes (7f 45 4c 46)
ELF_MAGIC="$(head -c 4 "${APP_BIN}" | od -An -tx1 | tr -d ' \n')"
if [[ "${ELF_MAGIC}" != "7f454c46" ]]; then
    echo "Solstice binary is not an ELF executable: ${APP_BIN}" >&2
    exit 1
fi

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "${TMP_DIR}"' EXIT

PACKAGE_NAME="Solstice-${LABEL}-linux-x64"
STAGE_DIR="${TMP_DIR}/${PACKAGE_NAME}"
mkdir -p "${STAGE_DIR}"

cp -a "${APP_BIN}" "${STAGE_DIR}/Solstice"
cp -a "${ONNX_SO}" "${STAGE_DIR}/libonnxruntime.so.1.32.0"
cp -a "${ONNX_SONAME}" "${STAGE_DIR}/libonnxruntime.so.1"
cp -a "${ONNX_LINK}" "${STAGE_DIR}/libonnxruntime.so"
cp -a "${PRISM_DIR}" "${STAGE_DIR}/prism"
cp -a "${VST3_BUNDLE}" "${STAGE_DIR}/Solstice.vst3"
cp -a "${LICENSE_FILE}" "${STAGE_DIR}/LICENSE"

LDD_OUTPUT="$(ldd "${STAGE_DIR}/Solstice")"
ONNX_RESOLVED="$(printf '%s\n' "${LDD_OUTPUT}" | awk '/libonnxruntime\.so\.1 / { print $3 }')"
if [[ -z "${ONNX_RESOLVED}" || "${ONNX_RESOLVED}" == "not" || "${ONNX_RESOLVED}" != "${STAGE_DIR}/"* ]]; then
    echo "libonnxruntime.so.1 must resolve inside ${STAGE_DIR}, got: ${ONNX_RESOLVED:-<missing>}" >&2
    printf '%s\n' "${LDD_OUTPUT}" >&2
    exit 1
fi

SMOKE_PREFIX=()
if [[ -z "${DISPLAY:-}" ]] && command -v xvfb-run >/dev/null 2>&1; then
    SMOKE_PREFIX=(xvfb-run -a)
fi

VERSION_FILE="${TMP_DIR}/version.txt"
"${SMOKE_PREFIX[@]}" "${STAGE_DIR}/Solstice" --version-file "${VERSION_FILE}"
if [[ ! -s "${VERSION_FILE}" ]]; then
    echo "Version smoke test produced an empty file." >&2
    exit 1
fi
"${SMOKE_PREFIX[@]}" "${STAGE_DIR}/Solstice" --prism help >/dev/null

mkdir -p "${OUTPUT_DIR}"
ARCHIVE_NAME="${PACKAGE_NAME}.tar.gz"
ARCHIVE_PATH="${OUTPUT_DIR}/${ARCHIVE_NAME}"
CHECKSUM_PATH="${ARCHIVE_PATH}.sha256"

tar -C "${TMP_DIR}" -czf "${ARCHIVE_PATH}" "${PACKAGE_NAME}"
(
    cd "${OUTPUT_DIR}"
    sha256sum "${ARCHIVE_NAME}" > "${ARCHIVE_NAME}.sha256"
)

echo "Packaged ${ARCHIVE_PATH}"
echo "Checksum ${CHECKSUM_PATH}"
