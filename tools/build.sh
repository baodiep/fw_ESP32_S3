#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
idf.py build
mkdir -p dist
(
    cd build
    python -m esptool --chip esp32s3 merge_bin -o ../dist/FNK0104N-ST77922-v0.3.0.bin @flash_args
)
(cd dist && sha256sum *.bin > SHA256SUMS)
