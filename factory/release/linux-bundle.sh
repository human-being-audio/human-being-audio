#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# The All Plugins archive for Ubuntu: each plug-in in its own directory as linux.sh lays it out, its
# companions' VST3s beside its own and its manual at the bundled version (release.py manual), and one
# INSTALL.txt (bundle.py install-txt).
#   linux-bundle.sh PAYLOADS MANIFEST OUTPUT
# PAYLOADS/<product>/ holds VST3/, Standalone/ and LICENSE as bundle.yml stages them.
set -euo pipefail
[[ $# -eq 3 ]] || { echo "Usage: $0 PAYLOADS MANIFEST OUTPUT" >&2; exit 64; }
payloads=$1
manifest=$2
output=$3
release=$(cd "$(dirname "$0")" && pwd)
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT

folder=$(python3 "$release/bundle.py" field "$manifest" folder)
file=$(python3 "$release/bundle.py" field "$manifest" files.linux)
python3 "$release/bundle.py" plugins "$manifest" > "$stage/plugins"
root="$stage/$folder"
while IFS=$'\t' read -r slug product version key name formats; do
    mkdir -p "$root/$product/VST3" "$root/$product/Standalone"
    cp -a "$payloads/$slug/VST3/$name.vst3" "$root/$product/VST3/"
    if [[ ,$formats, == *,Standalone,* ]]; then
        install -m 755 "$payloads/$slug/Standalone/$name" "$root/$product/Standalone/$name"
    fi
    if [[ $key == "$slug" ]]; then
        cp "$payloads/$slug/LICENSE" "$root/$product/"
        python3 "$release/release.py" manual "$slug" "$root/$product" --version "$version"
    fi
done < "$stage/plugins"
python3 "$release/bundle.py" install-txt "$manifest" > "$root/INSTALL.txt"
mkdir -p "$output"
tar -C "$stage" -czf "$output/$file" "$folder"
echo "Built $output/$file"
