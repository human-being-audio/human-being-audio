#!/usr/bin/env bash
# Build and check universal AAX bundles for Pro Tools Developer. Never signs or publishes.
#   aax.sh [--install] [PRODUCT...]   every product when none is named
# Set HBA_AAX_DSH to the local validator executable to run the Avid checks too.
# CMAKE_BUILD_PARALLEL_LEVEL sets how many compiles run at once.
set -euo pipefail
if [[ "$(uname)" != Darwin ]]; then
  echo "On Windows, configure with -DHBA_AAX=ON, build hba_aax and run python factory/release/aax.py check." >&2
  exit 2
fi
root="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$root"
install=""
if [[ "${1:-}" == --install ]]; then
  install=1
  shift
fi
products=("$@")
if [[ ${#products[@]} -eq 0 ]]; then
  read -r -a products <<< "$(python3 -c 'import json; print(*json.load(open("studio.json"))["products"])')"
fi
for slug in "${products[@]}"; do
  dir="$root/products/$slug"
  [[ "$slug" =~ ^[a-z0-9-]+$ && -d "$dir" ]] || { echo "Unknown product $slug" >&2; exit 2; }
  (cd "$dir" && cmake --preset ci -B build/aax -DHBA_AAX=ON '-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64' \
    -DCPM_SOURCE_CACHE="${CPM_SOURCE_CACHE:-$HOME/.cache/CPM}")
  cmake --build "$dir/build/aax" --target hba_aax
done
args=(check "${products[@]}")
if [[ -n "${HBA_AAX_DSH:-}" ]]; then
  args+=(--dsh "$HBA_AAX_DSH")
fi
python3 factory/release/aax.py "${args[@]}"
if [[ -n "$install" ]]; then
  # Never remove an existing (possibly signed) bundle for an unsigned development build.
  PYTHONPATH=factory/release python3 - "${products[@]}" <<'PY'
import shutil
import sys
from pathlib import Path

from aax import MAC_LOCATION, build_bundle

for slug in sys.argv[1:]:
    bundle = build_bundle(slug)
    print(shutil.copytree(bundle, Path(MAC_LOCATION) / bundle.name))
PY
fi
