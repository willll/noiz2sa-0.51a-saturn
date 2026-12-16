#!/bin/bash
# Builds the SH-1 smoke's two disc files into cd/data, from a checkout of
# Sega-Saturn-CDblock-SH1-Demo (BSD 3-Clause, LysergicWarp) whose build.py has run:
#   SH1EXT.BIN  the demo's disc extension (firmware-boot-asm), carrying its assembly card firmware
#   SMOKE.BIN   sh1/smoke-module.c, built with the demo's module kit in its SH-1 GCC image
# Both are committed, so the game builds without the demo. Rerun after changing the module.
# usage: tools/build_sh1_smoke.sh [DEMO_DIR]
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DEMO="$(cd "${1:-${ROOT}/../Sega-Saturn-CDblock-SH1-Demo}" && pwd)"
SH1_IMAGE="cd-block-sh1-demo/sh1-gcc:13.2.0-1"
BOOT="${DEMO}/src/disc-extensions/firmware-boot-asm/build/firmware-boot.bin"

[ -f "${BOOT}" ] || { echo "No ${BOOT}: run the demo's build and a disc's craft.py first" >&2; exit 1; }

mkdir -p "${ROOT}/sh1/build"
docker run --rm --user "$(id -u):$(id -g)" -v "${ROOT}/sh1:/work" -v "${DEMO}:/demo:ro" -w /work \
    "${SH1_IMAGE}" make KIT_DIR=/demo/src/module-kit/ build/smoke-module.bin build/smoke-moved.bin
python3 "${DEMO}/tools/package.py" "${ROOT}/sh1/build/smoke-module.bin" "${ROOT}/cd/data/SMOKE.BIN" \
    --moved "${ROOT}/sh1/build/smoke-moved.bin"
python3 "${DEMO}/tools/payload.py" encode "${BOOT}" "${ROOT}/cd/data/SH1EXT.BIN"
grep -E "smoke-module|make_|start|finish" "${ROOT}/sh1/build/"*.su 2>/dev/null || true
ls -l "${ROOT}/cd/data/SMOKE.BIN" "${ROOT}/cd/data/SH1EXT.BIN"
