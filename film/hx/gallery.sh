#!/bin/bash
# Run from film/. Gallery shots and the catalogue card always use the regular harness.
set -eu
: "${T:?}"
site=../web/public/media/hba-3x12
product=../products/hba-3x12
mkdir -p "$T/gallery"
i=0
for take in 01/55 21/130 01/210 01/290 21/440 21/523 68/600 67/680; do
  x=${take#*/}
  i=$((i+1))
  printf 'down %s 440\nup %s 440\nnote on\ntick 51\nshot %s/gallery/%d.png\n' "$x" "$x" "$T" "$i" > "$T/gallery.txt"
  "$product/build/dev/ui/hx-ui-snapshot" --script "$T/gallery.txt" "$product/presets/${take%/*}-"*.json --display-scale 2
  cwebp -quiet -m 5 -q 91 -sharp_yuv "$T/gallery/$i.png" -o "$site/gallery/$i.webp"
done
ffmpeg -v error -y -i "$T/gallery/1.png" -vf 'scale=1920:1200:flags=lanczos' -compression_level 9 "$product/press/screenshots/hba-3x12-interface.png"
ffmpeg -v error -y -i "$T/gallery/1.png" -vf 'scale=1728:1080:flags=lanczos,pad=1920:1080:96:0:0x090a0c' "$T/card.png"
cwebp -quiet -m 5 -q 93 -sharp_yuv "$T/card.png" -o "$site/hba-3x12-card.webp"
