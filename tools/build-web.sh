#!/bin/bash
# ==============================================================================
# tools/build-web.sh
#
# Builds the engine and examples for the browser with Emscripten and optionally
# packs an example into a Godot-style export zip (ready for itch.io).
#
# Equivalent to:
#
#   cmake --preset web-release
#   cmake --build --preset web-release
#
# Usage: tools/build-web.sh [options]
#
# Options:
#   -h, --help            Show this message
#   -p, --preset <name>   web-debug or web-release (default: web-release)
#   -j, --jobs <N>        Max parallel jobs (default: CPU count)
#       --export <name>   After building, write <build>/export/<name>.zip
#                         (the page is named index.html, as itch.io requires).
#                         Repeat for several targets, or use --export all.
#       --serve           Serve the build afterwards (tools/serve-web.py)
#
# Needs the Emscripten SDK: install it (see docs/web.md) and run
# `source <emsdk>/emsdk_env.sh` first, or set EMSDK to its folder.
#
# Examples:
#
#   tools/build-web.sh
#   tools/build-web.sh --export 08-sprite-sheet
# ==============================================================================

set -euo pipefail

ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." &> /dev/null && pwd)"
PRESET="web-release"
JOBS=""
SERVE=0
EXPORTS=()

usage() { sed -n '2,/^# ====*$/p;' "${BASH_SOURCE[0]}" | sed -n '3,/^# =====/p' | sed 's/^# \{0,1\}//' | head -n -1; }

while [[ $# -gt 0 ]]; do
    case "$1" in
        -h|--help)   usage; exit 0 ;;
        -p|--preset) PRESET="$2"; shift 2 ;;
        -j|--jobs)   JOBS="$2"; shift 2 ;;
        --export)    EXPORTS+=("$2"); shift 2 ;;
        --serve)     SERVE=1; shift ;;
        *) echo "build-web.sh: unknown option: $1" >&2; exit 2 ;;
    esac
done

# --- Emscripten SDK -----------------------------------------------------------
if ! command -v emcc >/dev/null 2>&1; then
    if [[ -n "${EMSDK:-}" && -f "${EMSDK}/emsdk_env.sh" ]]; then
        # shellcheck disable=SC1091
        source "${EMSDK}/emsdk_env.sh" >/dev/null
    fi
fi
if [[ -z "${EMSDK:-}" ]] || ! command -v emcc >/dev/null 2>&1; then
    cat >&2 <<MSG
build-web.sh: the Emscripten SDK was not found.
  Install it:  git clone https://github.com/emscripten-core/emsdk.git
               cd emsdk && ./emsdk install latest && ./emsdk activate latest
  Then run:    source /path/to/emsdk/emsdk_env.sh   (or export EMSDK=/path/to/emsdk)
  See docs/web.md.
MSG
    exit 1
fi

cd "$ROOT"
BUILD_DIR=".build/${PRESET}"

cmake --preset "${PRESET}"
cmake --build --preset "${PRESET}" ${JOBS:+-j "$JOBS"}

# --- Export zips --------------------------------------------------------------
BIN="${ROOT}/${BUILD_DIR}/examples/bin"

if [[ " ${EXPORTS[*]:-} " == *" all "* ]]; then
    EXPORTS=()
    for h in "${BIN}"/*.html; do EXPORTS+=("$(basename "${h%.html}")"); done
fi

for name in "${EXPORTS[@]:-}"; do
    [[ -z "$name" ]] && continue
    if [[ ! -f "${BIN}/${name}.html" ]]; then
        echo "build-web.sh: no export named '${name}' in ${BIN}" >&2; exit 1
    fi
    out="${ROOT}/${BUILD_DIR}/export"
    stage="$(mktemp -d)"
    mkdir -p "$out"

    # itch.io needs index.html at the zip root. Emscripten's loader refers to
    # <name>.js/.wasm/.data by name, so only the html is renamed.
    cp "${BIN}/${name}.html" "${stage}/index.html"
    for ext in js wasm data; do
        [[ -f "${BIN}/${name}.${ext}" ]] && cp "${BIN}/${name}.${ext}" "${stage}/"
    done
    cp "${BIN}/nezumi-logo.png" "${stage}/" 2>/dev/null || true

    rm -f "${out}/${name}.zip"
    ( cd "$stage" && python3 -c "
import sys, zipfile, os
with zipfile.ZipFile(sys.argv[1], 'w', zipfile.ZIP_DEFLATED) as z:
    for f in sorted(os.listdir('.')):
        z.write(f)
" "${out}/${name}.zip" )
    rm -rf "$stage"
    echo "Exported ${out}/${name}.zip"
done

if [[ $SERVE -eq 1 ]]; then
    exec python3 "${ROOT}/tools/serve-web.py" "${BIN}"
fi
