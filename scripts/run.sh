#!/usr/bin/env bash
set -euo pipefail

if [ ! -x build/devops_app ]; then
  ./scripts/build.sh
fi

./build/devops_app
