#!/bin/bash
# Builds cd/data/SMOKE.BIN, the SH-1 smoke module (sh1/smoke-module.c), with the module kit in
# sh1/module-kit/ and tools/package.py, both from Sega-Saturn-CDblock-SH1-Demo (BSD 3-Clause,
# LysergicWarp, see sh1/LICENSE). SMOKE.BIN is committed, so the game builds without this; rerun
# after changing the module. cd/data/SH1EXT.BIN, the demo's disc extension and card firmware, is
# committed as the demo built it.
# Needs Docker and an SH-1 GCC image (sh-elf-, -m1), by default the demo's.
# usage: tools/build_sh1_smoke.sh
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SH1_IMAGE="${SH1_IMAGE:-cd-block-sh1-demo/sh1-gcc:13.2.0-1}"

mkdir -p "${ROOT}/sh1/build"
docker run --rm --user "$(id -u):$(id -g)" -v "${ROOT}:/work" -w /work/sh1 \
    "${SH1_IMAGE}" make build/smoke-module.bin build/smoke-moved.bin
python3 "${ROOT}/tools/package.py" "${ROOT}/sh1/build/smoke-module.bin" "${ROOT}/cd/data/SMOKE.BIN" \
    --moved "${ROOT}/sh1/build/smoke-moved.bin"
ls -l "${ROOT}/cd/data/SMOKE.BIN"
