#!/usr/bin/env bash
# Builds the products' plug-ins as unsigned AAX on this Mac, for Pro Tools Developer, which loads unsigned AAX.
#   aax.sh [--install] [PRODUCT...]   every product when none is named
# Each product builds in products/<slug>/build/aax: the ci preset with HBA_AAX on (cmake/StudioProduct.cmake), only its
# AAX target. --install copies each bundle into the folder Pro Tools reads. Pro Tools itself loads an AAX only once
# PACE's tools have signed it, here, with the iLok: that step goes between the build and the copy.
# CMAKE_BUILD_PARALLEL_LEVEL sets how many compiles run at once.
set -euo pipefail
if [[ "$(uname)" != Darwin ]]; then
  echo "aax.sh builds on macOS. On Windows, configure a product with -DHBA_AAX=ON and build its hba_aax target." >&2
  exit 2
fi
root="$(cd "$(dirname "$0")/../.." && pwd)"
install=""
if [[ "${1:-}" == --install ]]; then
  install=1
  shift
fi
products=("$@")
if [[ ${#products[@]} -eq 0 ]]; then
  read -r -a products <<< "$(python3 -c 'import json, sys; print(" ".join(json.load(open(sys.argv[1]))["products"]))' \
    "$root/studio.json")"
fi
plugins="/Library/Application Support/Avid/Audio/Plug-Ins"
for slug in "${products[@]}"; do
  dir="$root/products/$slug"
  [[ -d "$dir" ]] || { echo "aax.sh: no product $slug under products/" >&2; exit 2; }
  (cd "$dir" && cmake --preset ci -B build/aax -DHBA_AAX=ON \
    -DCPM_SOURCE_CACHE="${CPM_SOURCE_CACHE:-$HOME/.cache/CPM}")
  cmake --build "$dir/build/aax" --target hba_aax
  while IFS= read -r -d '' bundle; do
    if [[ -n "$install" ]]; then
      rm -rf "${plugins:?}/$(basename "$bundle")"
      cp -R "$bundle" "$plugins/"
      echo "$plugins/$(basename "$bundle")"
    else
      echo "$bundle"
    fi
  done < <(find "$dir/build/aax" -path '*/Release/AAX/*.aaxplugin' -prune -print0)
done
