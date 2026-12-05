#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# One product's component packages, as release.py mac-packages lists them: each of its plug-ins' (release.py
# plugins) PACKAGES/<key>-vst3.pkg, -au.pkg and, for one with an app, -app.pkg, identified <bundle id>.vst3 and
# so on, then PACKAGES/$PRODUCT-notices.pkg; each bundle is signed first unless --unsigned. macos.sh joins them
# into the product's own installer and macos-bundle.sh joins every paid product's into the All Plugins
# installer, so both install the same files under the same receipts. ARTIFACTS holds every plug-in's VST3/,
# AU/ and Standalone/ bundles, as release.py stage and bundle.yml stage them. Needs PRODUCT, NAME and BUNDLE.
# NOTICES is the directory holding the product's LICENSE and README.md (default products/$PRODUCT).
set -euo pipefail

usage() {
    echo "Usage: $0 ARTIFACTS VERSION PACKAGES --sign APPLICATION_ID | --unsigned" >&2
    exit 64
}

[[ $# -ge 4 ]] || usage
artefacts=$1
version=$2
packages=$3
mode=$4

case "$mode" in
    --sign)
        [[ $# -eq 5 ]] || usage
        application_identity=$5
        ;;
    --unsigned)
        [[ $# -eq 4 ]] || usage
        ;;
    *)
        usage
        ;;
esac

repo=$(cd "$(dirname "$0")/../.." && pwd)
product_dir="$repo/products/$PRODUCT"
notices=${NOTICES:-$product_dir}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# Packages one plug-in's bundle so it installs at <location>, as PACKAGES/<key>-<component>.pkg identified
# <identifier>.<component>, signing it first unless --unsigned. Any further arguments go to pkgbuild.
package() {
    local bundle=$1 location=$2 key=$3 identifier=$4 component=$5 entitlements=$6
    shift 6
    local root="$work/root-$key-$component"
    local staged
    staged="$root/$(basename "$bundle")"
    local binary
    binary=$(basename "$bundle")
    binary=${binary%.*}

    # pkgbuild archives extended attributes and Installer restores them, so stage
    # a copy without them; a quarantine flag would make Gatekeeper block the plug-in.
    ditto --noextattr --noqtn "$bundle" "$staged"

    local slices
    slices=" $(lipo -archs "$staged/Contents/MacOS/$binary") "
    [[ $slices == *" arm64 "* && $slices == *" x86_64 "* ]] || { echo "Missing universal slice: $staged" >&2; exit 1; }
    if [[ $mode == --sign ]]; then
        local options=(--force --timestamp --options runtime --sign "$application_identity")
        [[ -n $entitlements ]] && options+=(--entitlements "$entitlements")
        codesign "${options[@]}" "$staged"
        codesign --verify --strict --verbose=2 "$staged"
    fi

    # Plug-ins and the app must install where the installer says, never be
    # "relocated" to wherever an older copy happens to live.
    pkgbuild --analyze --root "$root" "$work/$key-$component.plist"
    plutil -replace 0.BundleIsRelocatable -bool NO "$work/$key-$component.plist"

    pkgbuild --root "$root" \
             --component-plist "$work/$key-$component.plist" \
             --install-location "$location" \
             --identifier "$identifier.$component" \
             --version "$version" \
             "$@" \
             "$packages/$key-$component.pkg"
}

mkdir -p "$packages"
# Installer runs a package's scripts whenever it installs that package, so the first one (VST3)
# carries Livecut Redux's preinstall script, which removes old copies of all its bundles.
# A standalone gets the audio-input entitlement when it processes live input: when its Info.plist asks for the
# microphone, which JUCE writes for MICROPHONE_PERMISSION_ENABLED (every effect sets it; test_bundle.py checks).
scripts=()
if [[ $PRODUCT == livecut-redux ]]; then
    scripts=(--scripts "$product_dir/packaging/macos/scripts")
fi
while IFS=$'\t' read -r -u 3 key name identifier formats; do
    package "$artefacts/VST3/$name.vst3" "/Library/Audio/Plug-Ins/VST3" "$key" "$identifier" vst3 "" ${scripts[@]+"${scripts[@]}"}
    scripts=()
    package "$artefacts/AU/$name.component" "/Library/Audio/Plug-Ins/Components" "$key" "$identifier" au ""
    if [[ ,$formats, == *,Standalone,* ]]; then
        entitlements=""
        if plutil -extract NSMicrophoneUsageDescription raw -o - "$artefacts/Standalone/$name.app/Contents/Info.plist" >/dev/null 2>&1; then
            entitlements="$repo/factory/release/audio-input.entitlements"
        fi
        package "$artefacts/Standalone/$name.app" "/Applications" "$key" "$identifier" app "$entitlements"
    fi
done 3< <(python3 "$repo/factory/release/release.py" plugins "$PRODUCT")
mkdir "$work/notices"
cp "$notices/"{LICENSE,README.md} "$work/notices/"
pkgbuild --root "$work/notices" --identifier "$BUNDLE.notices" --version "$version" \
    --install-location "/Library/Application Support/Human Being Audio/$NAME" "$packages/$PRODUCT-notices.pkg"
