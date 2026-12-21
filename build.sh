#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")"

if [[ ! -f build/gen/data.rc || ! -f build/gen/data_ids.h ]]; then
    echo "Packing data resources..."
    python3 tools/pack_data.py
fi

make -j"$(nproc)" all build/test_isnad.exe
echo
echo "Application: dist/Isnad.exe"
echo "Tests:       build/test_isnad.exe"
