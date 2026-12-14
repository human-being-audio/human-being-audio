#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# The All Plugins archive for Ubuntu: each plug-in in its own directory as linux.sh lays it out, with LICENSE, this
# checkout's THIRD-PARTY-NOTICES.txt and its manual (bundle.py manuals), one INSTALL.txt (bundle.py install-txt),
# and install.sh (linux-install.sh) with the install.list it reads (bundle.py install-list).
#   linux-bundle.sh PAYLOADS MANIFEST OUTPUT
# PAYLOADS/<product>/ holds VST3/, Standalone/, LICENSE and, from a release that has them, CLAP/ and its manual,
# as bundle.yml stages them.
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
python3 "$release/bundle.py" manuals "$manifest" "$payloads"
root="$stage/$folder"
while IFS=$'\t' read -r slug product _ _ name formats; do
    mkdir -p "$root/$product/VST3" "$root/$product/Standalone"
    cp -a "$payloads/$slug/VST3/$name.vst3" "$root/$product/VST3/"
    if [[ ,$formats, == *,CLAP,* ]]; then
        mkdir -p "$root/$product/CLAP"
        cp "$payloads/$slug/CLAP/$name.clap" "$root/$product/CLAP/"
    fi
    if [[ ,$formats, == *,Standalone,* ]]; then
        install -m 755 "$payloads/$slug/Standalone/$name" "$root/$product/Standalone/$name"
    fi
    cp "$payloads/$slug/LICENSE" "$payloads/$slug/$product manual.html" "$release/../../THIRD-PARTY-NOTICES.txt" \
        "$root/$product/"
done < "$stage/plugins"
python3 "$release/bundle.py" install-txt "$manifest" > "$root/INSTALL.txt"
python3 "$release/bundle.py" install-list "$manifest" > "$root/install.list"
install -m 755 "$release/linux-install.sh" "$root/install.sh"
mkdir -p "$output"
tar -C "$stage" -czf "$output/$file" "$folder"
echo "Built $output/$file"
