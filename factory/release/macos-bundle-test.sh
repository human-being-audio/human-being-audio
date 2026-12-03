#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Qualifies the notarized All Plugins PKG on a clean Mac, from the repository root:
#   macos-bundle-test.sh MANIFEST PKG
# Installer must list one visible, preselected choice per plug-in; choosing one installs only it;
# the full install puts every plug-in's VST3, AU and app in place, signed by
# MACOS_APPLICATION_IDENTITY (when set) with the catalogue's identities; and the first plug-in runs
# through auval, the standalone check and pluginval as release.yml runs each product.
set -euo pipefail
manifest=$1
pkg=$2
release=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

python3 "$release/bundle.py" rows "$manifest" > "$work/rows"
installed() {
    [[ -e "/Library/Audio/Plug-Ins/VST3/$1.vst3" && -e "/Library/Audio/Plug-Ins/Components/$1.component" && -e "/Applications/$1.app" ]]
}
absent() {
    [[ ! -e "/Library/Audio/Plug-Ins/VST3/$1.vst3" && ! -e "/Library/Audio/Plug-Ins/Components/$1.component" && ! -e "/Applications/$1.app" ]]
}

installer -showChoicesXML -pkg "$pkg" -target / > "$work/shown.plist"
python3 "$release/bundle.py" check-choices "$manifest" "$work/shown.plist"

# Untick everything but the last plug-in: only its bundles may arrive.
chosen=$(tail -n 1 "$work/rows" | cut -f1)
if [[ $(wc -l < "$work/rows") -gt 1 ]]; then
    python3 "$release/bundle.py" choices "$manifest" --only "$chosen" > "$work/only.plist"
    sudo installer -pkg "$pkg" -target / -applyChoiceChangesXML "$work/only.plist"
    while IFS=$'\t' read -r slug name version identifier; do
        if [[ $slug == "$chosen" ]]; then
            installed "$name" || { echo "Choosing $name did not install it" >&2; exit 1; }
        else
            absent "$name" || { echo "$name was installed without being chosen" >&2; exit 1; }
        fi
    done < "$work/rows"
fi

sudo installer -pkg "$pkg" -target /
while IFS=$'\t' read -r slug name version identifier; do
    installed "$name" || { echo "The full install left out $name" >&2; exit 1; }
    for bundle in "/Library/Audio/Plug-Ins/VST3/$name.vst3" "/Library/Audio/Plug-Ins/Components/$name.component" "/Applications/$name.app"; do
        codesign --verify --strict --verbose=2 "$bundle"
        if [[ -n ${MACOS_APPLICATION_IDENTITY:-} ]]; then
            codesign -dvv "$bundle" 2>&1 | grep -Fx "Authority=$MACOS_APPLICATION_IDENTITY"
        fi
    done
    python3 "$release/verify_product.py" "$slug" "/Library/Audio/Plug-Ins/VST3/$name.vst3" --version "$version"
done < "$work/rows"

IFS=$'\t' read -r slug name version identifier < "$work/rows"
# The runner's AU registry may predate the just-installed bundles.
pkill -9 -x -u "$UID" AudioComponentRegistrar || [ "$?" -eq 1 ]
plist="/Library/Audio/Plug-Ins/Components/$name.component/Contents/Info.plist"
auval -strict -v "$(plutil -extract AudioComponents.0.type raw -o - "$plist")" \
    "$(plutil -extract AudioComponents.0.subtype raw -o - "$plist")" \
    "$(plutil -extract AudioComponents.0.manufacturer raw -o - "$plist")"
swift "$release/standalone-mac.swift" "/Applications/$name.app"
NAME=$name bash "$release/pluginval.sh" "/Library/Audio/Plug-Ins/VST3/$name.vst3"
