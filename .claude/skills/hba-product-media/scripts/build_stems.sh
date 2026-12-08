#!/bin/zsh
# Build and run the stem renderer (scripts/stems/render_stems.cpp) against factory/showcase, which already
# knows how to render Tract Form basses, chord pads and license-clean breaks.
# Usage: build_stems.sh <out-dir> [bpm] [name ...]   (names, e.g. "kick sub lead" or "hits stabs", render only those)
set -eu
here=${0:A:h}
repo=$(git -C "$here" rev-parse --show-toplevel)
home=${HBA_MEDIA_HOME:-$HOME/.cache/hba-media}
sc="$repo/factory/showcase"; b="$sc/build"
if [ ! -f "$b/CMakeCache.txt" ]; then
  cmake -S "$sc" -B "$b" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCPM_SOURCE_CACHE="$HOME/.cache/CPM" >/dev/null
fi
cmake --build "$b" --target tf_engine pf_engine >/dev/null
lib() { find "$b" -name "$1" | head -1; }
json=$(ls -d $HOME/.cache/CPM/nlohmann_json/*/include | head -1)
P="$repo/products"
mkdir -p "$home/bin"
xcrun clang++ -std=c++20 -O2 -DNDEBUG -I"$sc" -I"$P/tract-form/engine/include" -I"$P/tract-form/core/include" \
  -I"$P/pole-field/engine/include" -I"$P/pole-field/core/include" -I"$repo/modules/dsp/include" \
  -I"$repo/modules/core/include" -isystem "$repo/modules/dsp/third_party/hiir" -isystem "$json" \
  "$here/stems/render_stems.cpp" "$sc/clips_pole_field.cpp" "$sc/clips_tract_form.cpp" "$sc/showcase_sources.cpp" \
  "$(lib libpf_engine.a)" "$(lib libpf_core.a)" "$(lib libtf_engine.a)" "$(lib libtf_core.a)" \
  -o "$home/bin/render_stems"
"$home/bin/render_stems" "$repo" "$1" "${2:-172}" "${@:3}"
ls -la "$1"
