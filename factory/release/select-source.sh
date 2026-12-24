#!/usr/bin/env bash
# Called from the dispatch commit on main, before loading the selected checkout.
set -euo pipefail
source_sha=$1
dispatch=$2
[[ $source_sha =~ ^[0-9a-f]{40}$ ]] || { echo "Expected a full release commit SHA" >&2; exit 1; }
test "$(git rev-parse HEAD)" = "$dispatch"
# A merged topic's intermediate commits never went through main's release checks.
git rev-list --first-parent "$dispatch" | grep -Fx "$source_sha" >/dev/null || {
    echo "Release source must be on main's first-parent history" >&2
    exit 1
}
# Older workflows may not record the two commits or bind the installer to the pin.
git diff --exit-code --stat "$source_sha" "$dispatch" -- .github/workflows/release.yml
git checkout --detach "$source_sha"
test "$(git rev-parse HEAD)" = "$source_sha"
