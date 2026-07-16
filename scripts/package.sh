#!/usr/bin/env bash
set -euo pipefail

build_dir="${1:-build-package}"
dist_dir="${2:-${build_dir}/dist}"

cmake_arguments=(-S . -B "${build_dir}" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF)
if [ "$(uname -s)" = "Darwin" ]; then
  cmake_arguments+=("-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64")
fi

cmake "${cmake_arguments[@]}"
cmake --build "${build_dir}" --config Release --target devops_app
cpack --config "${build_dir}/CPackConfig.cmake" -C Release -B "${dist_dir}"

printf 'Packages created in %s\n' "${dist_dir}"
