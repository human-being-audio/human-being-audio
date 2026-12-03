#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

usage() {
    echo "Usage: $0 ARTIFACTS VERSION OUTPUT --sign APPLICATION_ID INSTALLER_ID | --unsigned" >&2
    exit 64
}

[[ $# -ge 4 ]] || usage
artefacts=$1
version=$2
output=$3
mode=$4

case "$mode" in
    --sign)
        [[ $# -eq 6 ]] || usage
        application_identity=$5
        installer_identity=$6
        sign=(--sign "$application_identity")
        ;;
    --unsigned)
        [[ $# -eq 4 ]] || usage
        sign=(--unsigned)
        ;;
    *)
        usage
        ;;
esac

repo=$(cd "$(dirname "$0")/../.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# The VST3, AU, app and notices packages; the installer always installs every one.
bash "$repo/factory/release/macos-components.sh" "$artefacts" "$version" "$work/packages" "${sign[@]}"

productbuild --synthesize \
    --package "$work/packages/$PRODUCT-vst3.pkg" \
    --package "$work/packages/$PRODUCT-au.pkg" \
    --package "$work/packages/$PRODUCT-app.pkg" \
    --package "$work/packages/$PRODUCT-notices.pkg" \
    "$work/distribution.xml"

python3 "$repo/factory/release/macos-welcome.py" "$work" "$PRODUCT"
mkdir -p "$output"
installer="$output/${NAME// /-}-$version.pkg"
product_options=(--distribution "$work/distribution.xml" --package-path "$work/packages" --resources "$work/resources")
[[ $mode == --sign ]] && product_options+=(--sign "$installer_identity" --timestamp)
productbuild "${product_options[@]}" "$installer"

echo "Built $installer"
