#!/usr/bin/env bash
# The product's Ubuntu archive: every plug-in's VST3 and CLAP (release.py plugins) and the app, from PAYLOAD as
# release.py stage lays it out, with LICENSE, the manual (release.py manual), INSTALL.txt, and install.sh
# (linux-install.sh) with the install.list it reads.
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
places="  $(listed "${bundles[@]}") into ~/.vst3/"
if ((${#claps[@]})); then
    places+="
  $(listed "${claps[@]}") into ~/.clap/"
fi
if [[ -f $root/Standalone/$NAME ]]; then
    places+="
  Standalone/$NAME, the app, into ~/.local/bin/$(printf '%s' "$NAME" | tr '[:upper:] ' '[:lower:]-')"
fi
cp "products/$PRODUCT/LICENSE" "$root/"
python3 factory/release/release.py manual "$PRODUCT" "$root" --version "$VERSION"
install -m 755 factory/release/linux-install.sh "$root/install.sh"
printf '.\t%s\t%s\n' "$NAME" "$VERSION" > "$root/install.list"
cat > "$root/INSTALL.txt" <<INSTALL
$PUBLISHER
$WEBSITE

$NAME $VERSION — Ubuntu 26.04 x86_64
Close your host and run ./install.sh in this directory. Without sudo, it copies
$places
and says what it replaced. Then rescan plug-ins in your host.
To uninstall, run ./install.sh --uninstall: it removes what install.sh installed, and nothing else.
How to play it: $NAME manual.html, beside this file. The newest copy is at $WEBSITE/plugins/$PRODUCT/manual
Source and dependency pins: https://github.com/$GITHUB_REPOSITORY/tree/$GITHUB_SHA/products/$PRODUCT
INSTALL
tar -C "$stage" -czf "dist/$LINUX_FILE" "$NAME"
