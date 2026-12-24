#!/usr/bin/env bash
# Run from the repository root with the signing secrets, either
#   notarize.sh                            by release.yml with the release.py env variables, or
#   notarize.sh --bundle MANIFEST PAYLOADS by bundle.yml for the All Plugins PKG (macos-bundle.sh).
# Imports the Developer ID certificates into a throwaway keychain, builds and signs the PKG (macos.sh),
# notarizes and staples it. For a product it then installs the PKG and checks the signature of each bundle
# of each of its plug-ins; macos-bundle-test.sh installs and checks the bundle, choice by choice.
set -euo pipefail
umask 077
manifest=""
if [[ ${1:-} == --bundle ]]; then
  [[ $# -eq 3 ]] || { echo "Usage: $0 [--bundle MANIFEST PAYLOADS]" >&2; exit 64; }
  manifest=$2
  payloads=$3
fi
work=$(mktemp -d)
keychain="$work/signing.keychain-db"
cleanup() {
  if [[ -e $keychain ]]; then security delete-keychain "$keychain"; fi
  rm -rf "$work"
}
trap cleanup EXIT
password=$(openssl rand -hex 32)
security create-keychain -p "$password" "$keychain"
security set-keychain-settings -lut 3600 "$keychain"
security unlock-keychain -p "$password" "$keychain"
for variable in MACOS_APPLICATION_P12 MACOS_INSTALLER_P12; do
  printf '%s' "${!variable}" | base64 -D > "$work/id.p12"
  security import "$work/id.p12" -k "$keychain" -P "$MACOS_P12_PASSWORD" -T /usr/bin/codesign -T /usr/bin/productbuild
done
security set-key-partition-list -S apple-tool:,apple: -s -k "$password" "$keychain" >/dev/null
security list-keychains -d user -s "$keychain" "$HOME/Library/Keychains/login.keychain-db"
if [[ -n $manifest ]]; then
  (umask 022; bash factory/release/macos-bundle.sh "$payloads" "$manifest" dist --sign "$MACOS_APPLICATION_IDENTITY" "$MACOS_INSTALLER_IDENTITY")
  pkg="dist/$(python3 factory/release/bundle.py field "$manifest" files.macos)"
else
  (umask 022; bash factory/release/macos.sh "$PAYLOAD" "$VERSION" dist --sign "$MACOS_APPLICATION_IDENTITY" "$MACOS_INSTALLER_IDENTITY")
  pkg="dist/$MACOS_FILE"
fi
printf '%s' "$NOTARY_API_KEY" | base64 -D > "$work/notary.p8"
xcrun notarytool submit "$pkg" --key "$work/notary.p8" --key-id "$NOTARY_API_KEY_ID" --issuer "$NOTARY_API_ISSUER_ID" --wait --output-format json > "$work/result.json"
cat "$work/result.json"
if ! jq -e '.status == "Accepted"' "$work/result.json" >/dev/null; then
  submission_id=$(jq -r '.id // empty' "$work/result.json")
  if [[ -n $submission_id ]]; then
    xcrun notarytool log "$submission_id" --key "$work/notary.p8" --key-id "$NOTARY_API_KEY_ID" --issuer "$NOTARY_API_ISSUER_ID" || true
  fi
  exit 1
fi
xcrun stapler staple "$pkg"
xcrun stapler validate "$pkg"
pkgutil --check-signature "$pkg"
spctl --assess --type install --verbose=2 "$pkg"
[[ -z $manifest ]] || exit 0
sudo installer -pkg "$pkg" -target /
plugins=$(python3 factory/release/release.py plugins "$PRODUCT")
while IFS=$'\t' read -r -u 3 key name identifier formats; do
  bundles=("/Library/Audio/Plug-Ins/VST3/$name.vst3" "/Library/Audio/Plug-Ins/Components/$name.component")
  if [[ ,$formats, == *,CLAP,* ]]; then
    bundles+=("/Library/Audio/Plug-Ins/CLAP/$name.clap")
  fi
  if [[ ,$formats, == *,Standalone,* ]]; then
    bundles+=("/Applications/$name.app")
  fi
  if [[ ,$formats, == *,AAX,* ]]; then
    aax="/Library/Application Support/Avid/Audio/Plug-Ins/$name.aaxplugin"
    python3 factory/release/aax_payload.py compare "$PAYLOAD/AAX/$name.aaxplugin" "$aax"
    bundles+=("$aax")
  fi
  for bundle in "${bundles[@]}"; do
    codesign --verify --strict --verbose=2 "$bundle"
    codesign -dvv "$bundle" 2>&1 | grep -Fx "Authority=$MACOS_APPLICATION_IDENTITY"
  done
done 3<<< "$plugins"
