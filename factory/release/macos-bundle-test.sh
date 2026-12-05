#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Qualifies the notarized All Plugins PKG on a clean Mac, from the repository root:
#   macos-bundle-test.sh MANIFEST PKG
# Installer must list one visible, preselected choice per plug-in; choosing one installs only it and its
# companions; the full install puts every plug-in's VST3, AU and app (a companion has none) in place, signed
# by MACOS_APPLICATION_IDENTITY (when set) with the catalogue's identities; and the first plug-in runs
# through auval, the standalone check and pluginval as release.yml runs each product.
set -euo pipefail
manifest=$1
pkg=$2
release=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

python3 "$release/bundle.py" rows "$manifest" > "$work/rows"
python3 "$release/bundle.py" plugins "$manifest" > "$work/plugins"
# bundles NAME FORMATS: where the full install puts each of a plug-in's bundles.
bundles() {
    echo "/Library/Audio/Plug-Ins/VST3/$1.vst3"
    echo "/Library/Audio/Plug-Ins/Components/$1.component"
    if [[ ,$2, == *,Standalone,* ]]; then
        echo "/Applications/$1.app"
    fi
}
installed() {
    local bundle
    while IFS= read -r bundle; do [[ -e $bundle ]] || return 1; done < <(bundles "$1" "$2")
}
absent() {
    local bundle
    while IFS= read -r bundle; do [[ ! -e $bundle ]] || return 1; done < <(bundles "$1" "$2")
}

installer -showChoicesXML -pkg "$pkg" -target / > "$work/shown.plist"
python3 "$release/bundle.py" check-choices "$manifest" "$work/shown.plist"

# Untick everything but the last plug-in: only its bundles may arrive.
chosen=$(tail -n 1 "$work/rows" | cut -f1)
if [[ $(wc -l < "$work/rows") -gt 1 ]]; then
    python3 "$release/bundle.py" choices "$manifest" --only "$chosen" > "$work/only.plist"
    sudo installer -pkg "$pkg" -target / -applyChoiceChangesXML "$work/only.plist"
    while IFS=$'\t' read -r slug product version key name formats; do
        if [[ $slug == "$chosen" ]]; then
            installed "$name" "$formats" || { echo "Choosing $product did not install $name" >&2; exit 1; }
        else
            absent "$name" "$formats" || { echo "$name was installed without choosing $product" >&2; exit 1; }
        fi
    done < "$work/plugins"
fi

sudo installer -pkg "$pkg" -target /
while IFS=$'\t' read -r -u 3 slug product version key name formats; do
    installed "$name" "$formats" || { echo "The full install left out $name" >&2; exit 1; }
    while IFS= read -r bundle; do
        codesign --verify --strict --verbose=2 "$bundle"
        if [[ -n ${MACOS_APPLICATION_IDENTITY:-} ]]; then
            codesign -dvv "$bundle" 2>&1 | grep -Fx "Authority=$MACOS_APPLICATION_IDENTITY"
        fi
    done < <(bundles "$name" "$formats")
    python3 "$release/verify_product.py" "$slug" "/Library/Audio/Plug-Ins/VST3/$name.vst3" --version "$version"
done 3< "$work/plugins"

IFS=$'\t' read -r slug name version identifier < "$work/rows"
bash "$release/validate-installed.sh" "$name" "/Library/Audio/Plug-Ins/VST3/$name.vst3" "/Applications/$name.app"
