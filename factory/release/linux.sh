#!/usr/bin/env bash
# The product's Ubuntu archive: every plug-in's VST3 and CLAP (release.py plugins) and the app, from PAYLOAD as
# release.py stage lays it out, with LICENSE, the manual (release.py manual) and INSTALL.txt.
set -euo pipefail
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
root="$stage/$NAME"
mkdir -p "$root/VST3" "$root/Standalone" dist
bundles=()
claps=()
while IFS=$'\t' read -r -u 3 key name identifier formats; do
    cp -a "$PAYLOAD/VST3/$name.vst3" "$root/VST3/"
    bundles+=("VST3/$name.vst3")
    if [[ ,$formats, == *,CLAP,* ]]; then
        mkdir -p "$root/CLAP"
        cp "$PAYLOAD/CLAP/$name.clap" "$root/CLAP/"
        claps+=("CLAP/$name.clap")
    fi
    if [[ ,$formats, == *,Standalone,* ]]; then
        install -m 755 "$PAYLOAD/Standalone/$name" "$root/Standalone/$name"
    fi
done 3< <(python3 factory/release/release.py plugins "$PRODUCT")
# listed A B C: "A, B and C".
listed() {
    if (($# == 1)); then
        printf '%s' "$1"
    else
        printf '%s and %s' "$(printf '%s, ' "${@:1:$#-1}" | sed 's/, $//')" "${!#}"
    fi
}
if ((${#bundles[@]} == 1)); then
    what="the entire ${bundles[0]} directory"
    copied="the copied bundle"
else
    what="the $(listed "${bundles[@]}") directories"
    copied="the copied bundles"
fi
clap=""
if ((${#claps[@]})); then
    clap="For a CLAP host, copy $(listed "${claps[@]}") into ~/.clap/ instead and rescan CLAP plugins.
"
    copied="what you copied"
fi
cp "products/$PRODUCT/LICENSE" "$root/"
python3 factory/release/release.py manual "$PRODUCT" "$root" --version "$VERSION"
cat > "$root/INSTALL.txt" <<INSTALL
$PUBLISHER
$WEBSITE

$NAME $VERSION — Ubuntu 26.04 x86_64
Close your host. Copy $what into ~/.vst3/
and rescan VST3 plugins in your host. Run Standalone/$NAME to use the app.
${clap}To uninstall, remove $copied and the extracted directory.
How to play it: $NAME manual.html, beside this file. The newest copy is at $WEBSITE/plugins/$PRODUCT/manual
Source and dependency pins: https://github.com/$GITHUB_REPOSITORY/tree/$GITHUB_SHA/products/$PRODUCT
INSTALL
tar -C "$stage" -czf "dist/$LINUX_FILE" "$NAME"
