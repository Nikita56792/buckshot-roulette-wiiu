#!/bin/bash
# Reproducible relocated build; never reuse the old absolute CMake cache.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
export DEVKITPPC="${DEVKITPPC:-$DEVKITPRO/devkitPPC}"
BUILD_DIR="${OPENBR_BUILD_DIR:-$ROOT/ports/wiiu/build_local}"
PYTHON_BIN="${OPENBR_PYTHON:-}"
if [ -z "$PYTHON_BIN" ]; then
    for candidate in python3.14 python3.13 python3; do
        if command -v "$candidate" >/dev/null && "$candidate" -c 'import PIL, numpy' 2>/dev/null; then
            PYTHON_BIN="$(command -v "$candidate")"
            break
        fi
    done
fi
if [ -z "$PYTHON_BIN" ]; then
    echo "Select a Python with Pillow/numpy using OPENBR_PYTHON." >&2
    exit 1
fi
CAFEGLSL_HOST="${CAFEGLSL_COMPILER:-}"
if [ -z "$CAFEGLSL_HOST" ]; then
    CAFEGLSL_HOST="$("$PYTHON_BIN" "$ROOT/tools/wiiu_port/prepare_cafeglsl.py" \
        --cache "$(dirname "$BUILD_DIR")/research/cafeglsl-native")"
fi
cmake -S "$ROOT/ports/wiiu" -B "$BUILD_DIR" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$DEVKITPRO/cmake/WiiU.cmake" \
    -DCMAKE_BUILD_TYPE=Release -DPython3_EXECUTABLE="$PYTHON_BIN" \
    -DOPENBR_OFFLINE_SHADERS=OFF -DCAFEGLSL_COMPILER="$CAFEGLSL_HOST"
cmake --build "$BUILD_DIR" --target openbr_wiiu -j "${OPENBR_JOBS:-8}"
