#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# The All Plugins archive for Ubuntu: each plug-in in its own directory as linux.sh lays it out,
# and one INSTALL.txt (bundle.py install-txt).
#   linux-bundle.sh PAYLOADS MANIFEST OUTPUT
# PAYLOADS/<product>/ holds VST3/, Standalone/, LICENSE and README.md as bundle.yml stages them.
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
python3 "$release/bundle.py" rows "$manifest" > "$stage/rows"
root="$stage/$folder"
while IFS=$'\t' read -r slug name version identifier; do
    mkdir -p "$root/$name/VST3" "$root/$name/Standalone"
    cp -a "$payloads/$slug/VST3/$name.vst3" "$root/$name/VST3/"
    install -m 755 "$payloads/$slug/Standalone/$name" "$root/$name/Standalone/$name"
    cp "$payloads/$slug/"{LICENSE,README.md} "$root/$name/"
done < "$stage/rows"
python3 "$release/bundle.py" install-txt "$manifest" > "$root/INSTALL.txt"
mkdir -p "$output"
tar -C "$stage" -czf "$output/$file" "$folder"
echo "Built $output/$file"
