#!/usr/bin/env bash
# delivered-bundle.sh OUT [--edition YEAR]
# Prints the version of the edition's newest All Plugins bundle in the private installer archive (nothing
# when it holds none) and writes that bundle's bundle.json to OUT when the archive holds one; OUT is
# removed otherwise. Run from the repository root. Reads INSTALLER_ARCHIVE_TOKEN.
set -euo pipefail
out=$1
shift
: "${INSTALLER_ARCHIVE_TOKEN:?INSTALLER_ARCHIVE_TOKEN is not set}"
export GH_TOKEN=$INSTALLER_ARCHIVE_TOKEN
repository=$(jq -r '.store.archiveRepository | ltrimstr("https://github.com/")' studio.json)
listing=$(mktemp)
trap 'rm -f "$listing"' EXIT
rm -f "$out"
gh api --paginate "repos/$repository/releases?per_page=100" \
  --jq '.[] | {tag_name, draft, prerelease, assets: [.assets[].name]}' > "$listing"
found=$(python3 factory/release/bundle.py delivered --releases "$listing" "$@")
[[ -n $found ]] || exit 0
IFS=$'\t' read -r tag version recorded <<<"$found"
if [[ $recorded == recorded ]]; then
  gh release download "$tag" --repo "$repository" -p bundle.json -O "$out"
fi
echo "$version"
