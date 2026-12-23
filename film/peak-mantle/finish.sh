#!/bin/bash
# Run from film/ with W set to the work folder and V to the delivery folder, once score.py has run.
# BROWSER names a copy of the headless browser, where the one Remotion downloads hangs. FRAMES=60 is a two-second trial.
set -euo pipefail
: "${W:?}" "${V:?}"
name="Peak Mantle Walkthrough"
work="$W/encode"
mkdir -p "$work" "$V/Stems"
ff=(ffmpeg -nostdin -v error -xerror -y)
browser=(${BROWSER:+--browser-executable="$BROWSER"})
tags=(-pix_fmt yuv420p -colorspace bt709 -color_primaries bt709 -color_trc bt709 -color_range tv)
frames=${FRAMES:-$(node -p "require('./peak-mantle/film.json').frames")}
npx remotion bundle src/peak-mantle.tsx --out-dir="$work/bundle" --log=error
npx remotion still "$work/bundle" PeakMantlePoster "$V/Thumbnail.png" ${browser[@]+"${browser[@]}"} --log=error
# The composition is 1920x1080; scale 2 draws its type and graphics at 4K, over 4K takes.
picture() {
  npx remotion render "$work/bundle" PeakMantle "$work/$1.mp4" ${browser[@]+"${browser[@]}"} --frames="$2-$3" \
    --scale=2 --image-format=jpeg --jpeg-quality=98 --color-space=bt709 --crf=14 --x264-preset=fast --muted \
    --concurrency=4 --gl=angle --log=error
}
half=$((frames / 2))
picture a 0 $((half - 1)) &
first=$!
picture b "$half" $((frames - 1))
wait "$first"
printf "file '%s'\n" "$work/a.mp4" "$work/b.mp4" > "$work/halves.txt"
"${ff[@]}" -f concat -safe 0 -i "$work/halves.txt" -c copy "$work/picture.mp4"
drawn=$(ffprobe -v error -count_packets -select_streams v -show_entries stream=nb_read_packets -of csv=p=0 "$work/picture.mp4")
if [ "${drawn%,}" -ne "$frames" ]; then
  echo "The picture has $drawn frames, the film $frames." >&2
  exit 1
fi
mux() { "${ff[@]}" -i "$work/picture.mp4" -i "public/pm/$1.wav" -map 0:v -map 1:a -c:v copy "${@:3}" "$V/$2"; }
aac=(-c:a aac -ar 48000 -b:a 320k -movflags +faststart)
mux mix "$name 4K for YouTube.mov" -c:a pcm_s24le
mux mix "$name 4K.mp4" "${aac[@]}"
mux instrumental "$name 4K, without narration.mp4" "${aac[@]}"
"${ff[@]}" -i "$V/$name 4K.mp4" -vf scale=1920:1080:flags=lanczos -c:v libx264 -preset slow -crf 15 "${tags[@]}" \
  -c:a copy -movflags +faststart "$V/$name 1080p.mp4"
"${ff[@]}" -i "$V/$name 4K.mp4" -vf scale=1280:720:flags=lanczos -c:v libx264 -preset slow -crf 20 "${tags[@]}" \
  -c:a aac -b:a 160k -movflags +faststart "$V/$name 720p.mp4"
cp public/pm/{voice,music,bed}.wav "$V/Stems/"
cp public/pm/captions.srt "$V/$name.srt"
cp public/pm/captions.vtt "$V/$name.vtt"
