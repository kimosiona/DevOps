#!/usr/bin/env bash
set -euo pipefail

cmake -S . -B build
cmake --build build

if command -v ctest >/dev/null 2>&1; then
  ctest --test-dir build --output-on-failure
else
  echo "ctest not found; build completed."
fi
