#!/bin/zsh
# Build the preset -> plug-in state printer for one product, against the repo's current sources.
# Rebuilds the product's core library first (engine-only, no JUCE), so the tool always matches HEAD.
# Usage: build_preset2state.sh <product-slug> [repo-root]   ->  ~/.cache/hba-media/bin/preset2state-<slug>
set -eu
slug=$1
here=${0:A:h}
repo=${2:-$(git -C "$here" rev-parse --show-toplevel)}
home=${HBA_MEDIA_HOME:-$HOME/.cache/hba-media}
src="$here/preset2state/$slug.cpp"
[ -f "$src" ] || { echo "no $src: write one following the others (print @name, any @meta rows, then key<TAB>value<TAB>name)"; exit 1; }
p="$repo/products/$slug"
ns=$(ls "$p/core/include" | head -1)       # tf, pf, cl, tg, sb, ln, dt, pv ...
build=""
for b in media engine dev; do [ -f "$p/build/$b/CMakeCache.txt" ] && { build="$p/build/$b"; break; }; done
if [ -z "$build" ]; then
  build="$p/build/engine"
  cmake --preset engine -S "$p" -DCPM_SOURCE_CACHE="$HOME/.cache/CPM" >/dev/null
fi
cmake --build "$build" --target "${ns}_core" >/dev/null
lib=$(find "$build" -name "lib${ns}_core.a" | head -1)
json=$(ls -d $HOME/.cache/CPM/nlohmann_json/*/include | head -1)
mkdir -p "$home/bin"
xcrun clang++ -std=c++20 -O1 -I"$p/core/include" -I"$repo/modules/dsp/include" -I"$repo/modules/core/include" \
  -isystem "$json" "$src" "$lib" -o "$home/bin/preset2state-$slug"
echo "$home/bin/preset2state-$slug"
