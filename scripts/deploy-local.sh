#!/usr/bin/env bash

set -euo pipefail

artifact_path="${1:-build/devops_app}"
deploy_root="${2:-/tmp/devops_app}"
release_id="${3:-local}"

if [[ ! -f "${artifact_path}" ]]; then
    echo "Deploy failed: artifact does not exist: ${artifact_path}" >&2
    exit 1
fi

release_dir="${deploy_root}/releases/${release_id}"
current_temp="${deploy_root}/.devops_app.${release_id}.tmp"
current_binary="${deploy_root}/devops_app"

mkdir -p "${release_dir}"
cp "${artifact_path}" "${release_dir}/devops_app"
chmod 0755 "${release_dir}/devops_app"

cp "${release_dir}/devops_app" "${current_temp}"
chmod 0755 "${current_temp}"
mv -f "${current_temp}" "${current_binary}"

printf 'release=%s\nartifact=%s\n' "${release_id}" "${release_dir}/devops_app" \
    > "${deploy_root}/deployment.txt"

if [[ ! -x "${current_binary}" ]]; then
    echo "Deploy failed: deployed binary is not executable: ${current_binary}" >&2
    exit 1
fi

echo "Deployed ${artifact_path} to ${current_binary}"
if command -v shasum >/dev/null 2>&1; then
    shasum -a 256 "${current_binary}"
elif command -v sha256sum >/dev/null 2>&1; then
    sha256sum "${current_binary}"
fi
