#!/usr/bin/env bash
# The product's Ubuntu archive: every plug-in's VST3 (release.py plugins) and the app, from PAYLOAD as
# release.py stage lays it out, with LICENSE, the manual (release.py manual) and INSTALL.txt.
set -euo pipefail
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
root="$stage/$NAME"
mkdir -p "$root/VST3" "$root/Standalone" dist
bundles=()
while IFS=$'\t' read -r -u 3 key name identifier formats; do
    cp -a "$PAYLOAD/VST3/$name.vst3" "$root/VST3/"
    bundles+=("VST3/$name.vst3")
    if [[ ,$formats, == *,Standalone,* ]]; then
        install -m 755 "$PAYLOAD/Standalone/$name" "$root/Standalone/$name"
    fi
done 3< <(python3 factory/release/release.py plugins "$PRODUCT")
count=${#bundles[@]}
if ((count == 1)); then
    what="the entire ${bundles[0]} directory"
    copied=bundle
else
    what="the $(printf '%s, ' "${bundles[@]:0:count-1}" | sed 's/, $//') and ${bundles[count-1]} directories"
    copied=bundles
fi
cp "products/$PRODUCT/LICENSE" "$root/"
python3 factory/release/release.py manual "$PRODUCT" "$root" --version "$VERSION"
cat > "$root/INSTALL.txt" <<INSTALL
$PUBLISHER
$WEBSITE

$NAME $VERSION — Ubuntu 26.04 x86_64
Close your host. Copy $what into ~/.vst3/
and rescan VST3 plugins in your host. Run Standalone/$NAME to use the app.
To uninstall, remove the copied $copied and the extracted directory.
How to play it: $NAME manual.html, beside this file. The newest copy is at $WEBSITE/plugins/$PRODUCT/manual
Source and dependency pins: https://github.com/$GITHUB_REPOSITORY/tree/$GITHUB_SHA/products/$PRODUCT
INSTALL
tar -C "$stage" -czf "dist/$LINUX_FILE" "$NAME"
