#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"

BUILD_DIR="${REPO_ROOT}/build/macos-arm64-release"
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

APP_BUNDLE="${BUILD_DIR}/src/app/Solstice_artefacts/Release/Solstice.app"
APP_MACOS_DIR="${APP_BUNDLE}/Contents/MacOS"
APP_BIN="${APP_MACOS_DIR}/Solstice"
ONNX_DYLIB="${APP_MACOS_DIR}/libonnxruntime.1.32.0.dylib"
ONNX_SONAME="${APP_MACOS_DIR}/libonnxruntime.1.dylib"
PRISM_DIR="${APP_MACOS_DIR}/prism"
VST3_BUNDLE="${BUILD_DIR}/src/plugin/SolsticeVST3_artefacts/Release/VST3/Solstice.vst3"
VST3_BIN="${VST3_BUNDLE}/Contents/MacOS/Solstice"
LICENSE_FILE="${REPO_ROOT}/LICENSE"

[[ -f "${APP_BIN}" ]] || { echo "Missing Solstice binary: ${APP_BIN}" >&2; exit 1; }
[[ -f "${ONNX_DYLIB}" ]] || { echo "Missing ONNX Runtime dylib: ${ONNX_DYLIB}" >&2; exit 1; }
[[ -e "${ONNX_SONAME}" ]] || { echo "Missing ONNX Runtime symlink: ${ONNX_SONAME}" >&2; exit 1; }
[[ -f "${PRISM_DIR}/model.onnx" ]] || { echo "Missing PRISM model: ${PRISM_DIR}/model.onnx" >&2; exit 1; }
[[ -f "${PRISM_DIR}/muscriptor_worker.py" ]] || { echo "Missing PRISM worker: ${PRISM_DIR}/muscriptor_worker.py" >&2; exit 1; }
[[ -f "${VST3_BIN}" ]] || { echo "Missing VST3 binary: ${VST3_BIN}" >&2; exit 1; }
[[ -f "${LICENSE_FILE}" ]] || { echo "Missing license file: ${LICENSE_FILE}" >&2; exit 1; }

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "${TMP_DIR}"' EXIT

PACKAGE_NAME="Solstice-${LABEL}-macos-arm64"
STAGE_DIR="${TMP_DIR}/${PACKAGE_NAME}"
STAGE_APP="${STAGE_DIR}/Solstice.app"
STAGE_APP_MACOS="${STAGE_APP}/Contents/MacOS"
STAGE_APP_BIN="${STAGE_APP_MACOS}/Solstice"
STAGE_VST3="${STAGE_DIR}/Solstice.vst3"
STAGE_VST3_BIN="${STAGE_VST3}/Contents/MacOS/Solstice"

mkdir -p "${STAGE_DIR}"
cp -a "${APP_BUNDLE}" "${STAGE_APP}"
cp -a "${VST3_BUNDLE}" "${STAGE_VST3}"
cp -a "${LICENSE_FILE}" "${STAGE_DIR}/LICENSE"

# Relocate non-system dylib dependencies inside Solstice.app/Contents/MacOS.
relocate_binary() {
    local target="$1"
    local deps
    deps="$(otool -L "${target}" | tail -n +2 | awk '{ print $1 }')"
    while IFS= read -r dep; do
        [[ -z "${dep}" ]] && continue
        case "${dep}" in
            /System/Library/*|/usr/lib/*|@rpath/*|@executable_path/*|@loader_path/*)
                continue
                ;;
        esac
        local base
        base="$(basename "${dep}")"
        local dest="${STAGE_APP_MACOS}/${base}"
        if [[ ! -f "${dest}" ]]; then
            local src="${dep}"
            if [[ -L "${src}" ]]; then
                src="$(python3 -c 'import os, sys; print(os.path.realpath(sys.argv[1]))' "${src}")"
            fi
            [[ -f "${src}" ]] || { echo "Missing referenced dylib: ${dep}" >&2; exit 1; }
            cp -L "${src}" "${dest}"
            chmod u+w "${dest}"
            install_name_tool -id "@executable_path/${base}" "${dest}"
        fi
        chmod u+w "${target}"
        if [[ "${target}" == "${dest}" ]]; then
            continue
        fi
        install_name_tool -change "${dep}" "@executable_path/${base}" "${target}"
    done <<< "${deps}"
}

for _pass in 1 2 3; do
    relocate_binary "${STAGE_APP_BIN}"
    for dylib in "${STAGE_APP_MACOS}"/*.dylib; do
        [[ -L "${dylib}" ]] && continue
        [[ -f "${dylib}" ]] || continue
        relocate_binary "${dylib}"
    done
done

# Ad-hoc sign after install_name_tool rewrites.
codesign --force --deep --sign - "${STAGE_APP}"
codesign --force --deep --sign - "${STAGE_VST3}"

check_no_external_deps() {
    local target="$1"
    local bad
    bad="$(otool -L "${target}" | tail -n +2 | awk '{ print $1 }' | grep -E '^(/opt/homebrew/|/usr/local/|.*/build/)' || true)"
    if [[ -n "${bad}" ]]; then
        echo "External non-system dylib reference in ${target}:" >&2
        printf '%s\n' "${bad}" >&2
        exit 1
    fi
}

check_no_external_deps "${STAGE_APP_BIN}"
for dylib in "${STAGE_APP_MACOS}"/*.dylib; do
    [[ -L "${dylib}" ]] && continue
    [[ -f "${dylib}" ]] || continue
    check_no_external_deps "${dylib}"
done
check_no_external_deps "${STAGE_VST3_BIN}"

VERSION_FILE="${TMP_DIR}/version.txt"
"${STAGE_APP_BIN}" --version-file "${VERSION_FILE}"
if [[ ! -s "${VERSION_FILE}" ]]; then
    echo "Version smoke test produced an empty file." >&2
    exit 1
fi
"${STAGE_APP_BIN}" --prism help >/dev/null

mkdir -p "${OUTPUT_DIR}"
ARCHIVE_NAME="${PACKAGE_NAME}.tar.gz"
ARCHIVE_PATH="${OUTPUT_DIR}/${ARCHIVE_NAME}"
CHECKSUM_PATH="${ARCHIVE_PATH}.sha256"

tar -C "${TMP_DIR}" -czf "${ARCHIVE_PATH}" "${PACKAGE_NAME}"
(
    cd "${OUTPUT_DIR}"
    shasum -a 256 "${ARCHIVE_NAME}" > "${ARCHIVE_NAME}.sha256"
)

echo "Packaged ${ARCHIVE_PATH}"
echo "Checksum ${CHECKSUM_PATH}"
