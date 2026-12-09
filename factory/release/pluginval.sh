#!/usr/bin/env bash
# The one pinned pluginval for CI and releases.
#   pluginval.sh PLUGIN       release check: strictness 10, plus the installed Audio Unit named $NAME on macOS
#   pluginval.sh --fetch DIR  keep the verified archive in DIR (a CI cache), unpack it there and print the binary path
set -euo pipefail
version=v1.0.4
case "${RUNNER_OS:-}" in
  macOS) bin=pluginval.app/Contents/MacOS/pluginval; digest=3c4c533bda0c5059eea3ddaea752d757ee2025041f0f47e6bcb0e87f6082b29f ;;
  Windows) bin=pluginval.exe; digest=c08e61ce3b96db41636f8ec7e76f4c7e2c13ebdac7fa1b5a1f52b4f32ec715ab ;;
  Linux) bin=pluginval; digest=c01c49d8063965c4c2dea8324468336768f5c9139e0b1caebde14c2400b55352 ;;
  *) echo "pluginval.sh: set RUNNER_OS to macOS, Windows or Linux" >&2; exit 2 ;;
esac

# A Windows runner may carry no unzip (main's build of 2026-12-09 found none); Windows' own tar reads a zip.
unpack() {
  if command -v unzip >/dev/null; then unzip -q -o "$1" -d "$2"; return; fi
  mkdir -p "$2"
  "${SYSTEMROOT:?no Windows tar and no unzip}/System32/tar.exe" -xf "$1" -C "$2"
}

fetch() {
  local dir=$1 zip=$1/pluginval_${RUNNER_OS}-${version}.zip actual
  mkdir -p "$dir"
  if [[ ! -f $zip ]]; then
    curl -fsSL "https://github.com/Tracktion/pluginval/releases/download/${version}/pluginval_${RUNNER_OS}.zip" -o "$zip"
  fi
  # Verify on every use, so a cached archive is held to the same digest as a fresh download.
  if [[ $RUNNER_OS == macOS ]]; then actual=$(shasum -a 256 <"$zip"); else actual=$(sha256sum <"$zip"); fi
  if [[ ${actual%% *} != "$digest" ]]; then
    rm -f "$zip"
    echo "pluginval.sh: ${zip##*/} does not match the pinned SHA-256" >&2
    exit 1
  fi
  unpack "$zip" "$dir/$version" >&2
  printf '%s\n' "$dir/$version/$bin"
}

if [[ ${1:-} == --fetch ]]; then
  fetch "${2:?pluginval.sh --fetch needs a directory}"
  exit
fi

dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
pluginval=$(fetch "$dir")
# pluginval gives each test 30 seconds unless told otherwise. Measured 2026-12-06 and 2026-12-07: Continuum's Audio
# Unit takes 26 seconds in the auval test on the release runner and 36 to 42 on a loaded Mac, so the default fails a
# sound plug-in. CI gives every test five minutes; so does a release.
"$pluginval" --strictness-level 10 --timeout-ms 300000 --validate "$1"
if [[ $RUNNER_OS == macOS ]]; then
  "$pluginval" --strictness-level 10 --timeout-ms 300000 --validate "/Library/Audio/Plug-Ins/Components/$NAME.component"
fi
