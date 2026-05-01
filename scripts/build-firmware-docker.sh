#!/usr/bin/env bash
set -euo pipefail

BUILD_DIR="${BUILD_DIR:-build-docker}"
GENERATOR="${GENERATOR:-Unix Makefiles}"

cmake -S . -B "${BUILD_DIR}" -G "${GENERATOR}" -DPICO_SDK_PATH="${PICO_SDK_PATH}"
cmake --build "${BUILD_DIR}" --parallel "$(nproc)"

echo
echo "Firmware outputs:"
find "${BUILD_DIR}" -maxdepth 1 -type f \( -name '*.uf2' -o -name '*.elf' -o -name '*.bin' -o -name '*.hex' \) -print
