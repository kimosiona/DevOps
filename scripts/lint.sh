#!/usr/bin/env bash
set -euo pipefail

if command -v cppcheck >/dev/null 2>&1; then
  cppcheck --enable=all --std=c++17 --suppress=missingIncludeSystem src include
else
  echo "cppcheck not found; skip local static analysis."
fi
