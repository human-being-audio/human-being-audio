#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# The All Plugins PKG: every bundled product's component packages (macos-components.sh, the same
# packages its own installer holds) in one product archive whose Installation Type screen shows one
# preselected checkbox per plug-in (bundle.py distribution).
#   macos-bundle.sh PAYLOADS MANIFEST OUTPUT --sign APPLICATION_ID INSTALLER_ID | --unsigned
# PAYLOADS/<product>/ holds VST3/, AU/, Standalone/, LICENSE and, from a release that has them, CLAP/ and its
# manual, as bundle.yml stages them; bundle.py manuals gives the others theirs.
# MANIFEST is the bundle.json from `bundle.py plan`.
set -euo pipefail

usage() {
    echo "Usage: $0 PAYLOADS MANIFEST OUTPUT --sign APPLICATION_ID INSTALLER_ID | --unsigned" >&2
    exit 64
}

[[ $# -ge 4 ]] || usage
payloads=$1
manifest=$2
output=$3
mode=$4

case "$mode" in
    --sign)
        [[ $# -eq 6 ]] || usage
        installer_identity=$6
        sign=(--sign "$5")
        ;;
    --unsigned)
        [[ $# -eq 4 ]] || usage
        sign=(--unsigned)
        ;;
    *)
        usage
        ;;
esac

release=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

python3 "$release/bundle.py" manuals "$manifest" "$payloads"
python3 "$release/bundle.py" rows "$manifest" > "$work/rows"
while IFS=$'\t' read -r slug name version identifier; do
    python3 "$release/bundle.py" product-plugins "$manifest" "$slug" > "$work/plugins-$slug" </dev/null
    PRODUCT=$slug NAME=$name BUNDLE=$identifier NOTICES="$payloads/$slug" PLUGIN_LIST="$work/plugins-$slug" \
        bash "$release/macos-components.sh" "$payloads/$slug" "$version" "$work/packages" "${sign[@]}" </dev/null
done < "$work/rows"

python3 "$release/bundle.py" distribution "$manifest" > "$work/distribution.xml"
python3 "$release/macos-welcome.py" "$work" --bundle "$manifest"
mkdir -p "$output"
installer="$output/$(python3 "$release/bundle.py" field "$manifest" files.macos)"
product_options=(--distribution "$work/distribution.xml" --package-path "$work/packages" --resources "$work/resources")
[[ $mode == --sign ]] && product_options+=(--sign "$installer_identity" --timestamp)
productbuild "${product_options[@]}" "$installer"

echo "Built $installer"
