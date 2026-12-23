#!/usr/bin/env bash
# The one pinned clap-validator for CI and releases.
#   clap-validator.sh PLUGIN...  validates each CLAP and fails if any test fails (a warning or a skipped test passes)
# CLAP_VALIDATOR_CACHE=DIR keeps the verified archive in DIR (a CI cache) instead of a temporary folder.
set -euo pipefail
version=0.4.1
build=0.4.1-127-g152b982
case "${RUNNER_OS:-}" in
  macOS) asset=macos-universal; bin=binaries/clap-validator; digest=bbec8cd7d18274e549d5d8c12ece3cec54be966129388dd2e742b9957f2ba9f1 ;;
  Windows) asset=windows; bin=clap-validator.exe; digest=d935c3af0a45c3911ea2e900f4aa5d6709dac82bb485f0c4ce28648ab2cd0c10 ;;
  Linux) asset=ubuntu-22.04; bin=clap-validator; digest=49edadcfb407ea0dd946ce418300e853fbd2660fa4b0d00e4f19ff8eef24ad90 ;;
  *) echo "clap-validator.sh: set RUNNER_OS to macOS, Windows or Linux" >&2; exit 2 ;;
esac
[[ $# -gt 0 ]] || { echo "Usage: clap-validator.sh PLUGIN..." >&2; exit 64; }

# A Windows runner may carry no unzip (main's build of 2026-12-09 found none); Windows' own tar reads a zip.
unpack() {
  if command -v unzip >/dev/null; then unzip -q -o "$1" -d "$2"; return; fi
  mkdir -p "$2"
  "${SYSTEMROOT:?no Windows tar and no unzip}/System32/tar.exe" -xf "$1" -C "$2"
}

if [[ -n ${CLAP_VALIDATOR_CACHE:-} ]]; then
  dir=$CLAP_VALIDATOR_CACHE
else
  dir=$(mktemp -d)
  trap 'rm -rf "$dir"' EXIT
fi
zip=$dir/clap-validator-${build}-${asset}.zip
mkdir -p "$dir"
if [[ ! -f $zip ]]; then
  curl -fsSL "https://github.com/free-audio/clap-validator/releases/download/${version}/${zip##*/}" -o "$zip"
fi
# Verify on every use, so a cached archive is held to the same digest as a fresh download.
if [[ $RUNNER_OS == macOS ]]; then actual=$(shasum -a 256 <"$zip"); else actual=$(sha256sum <"$zip"); fi
if [[ ${actual%% *} != "$digest" ]]; then
  rm -f "$zip"
  echo "clap-validator.sh: ${zip##*/} does not match the pinned SHA-256" >&2
  exit 1
fi
rm -rf "${dir:?}/$version"
unpack "$zip" "$dir/$version"
# The macOS and Linux archives hold a tarball of the binary: under binaries/ on macOS, at its root on Linux.
if [[ $RUNNER_OS != Windows ]]; then
  tar -xzf "$dir/$version"/*.tar.gz -C "$dir/$version"
fi

# A plug-in may open on a factory preset, as most of the studio's do, so right after it loads its values are that
# preset's, not its parameters' defaults (the values a host's and the editor's reset go to).
# Each plug-in is validated alone, so what one is excused from is still checked for the others.
failed=0
for plugin in "$@"; do
  exclude='^param-default-values$'
  # param-conversions divides by the number of parameters, and Stage Sound has none.
  [[ ${plugin##*/} == 'Stage Sound.clap' ]] && exclude='^param-(default-values|conversions)$'
  "$dir/$version/$bin" validate --only-failed --exclude "$exclude" "$plugin" || failed=1
done
exit "$failed"
