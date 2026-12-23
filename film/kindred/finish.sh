#!/bin/bash
# Run from film/ with W set to the work folder and V to the delivery folder, once edit.py and mix.py have run.
# BROWSER names a copy of the headless browser, where the one Remotion downloads hangs.
set -eu
: "${W:?}" "${V:?}"
src=public/kindred
title="Kindred Walkthrough"
if ! grep -q " 0 with estimated lengths" <(python3 kindred/edit.py "$W"); then
  echo "The narration is missing lines: run voiceover.py split first." >&2
  exit 1
fi
mkdir -p "$V/Stems" "$W/encode"
ff=(ffmpeg -nostdin -v error -xerror -y)
browser=(${BROWSER:+--browser-executable="$BROWSER"})
npx remotion bundle src/walkthrough.ts --out-dir="$W/bundle" --log=error
npx remotion still "$W/bundle" KindredPoster "$W/poster.png" ${browser[@]+"${browser[@]}"} --log=error
"${ff[@]}" -i "$W/poster.png" -q:v 2 "$V/Thumbnail.jpg"
frames=$(node -p "Math.round(require('./kindred/cut.json').seconds * 30)")
half=$((frames / 2))
picture() {
  npx remotion render "$W/bundle" Kindred "$W/encode/$1.mp4" ${browser[@]+"${browser[@]}"} --props='{"sound":false}' \
    --frames="$2-$3" --image-format=jpeg --jpeg-quality=98 --color-space=bt709 --crf=14 --x264-preset=fast --muted \
    --concurrency=3 --gl=angle --log=error
}
picture a 0 $((half - 1)) &
first=$!
picture b "$half" $((frames - 1))
wait "$first"
printf "file '%s'\nfile '%s'\n" "$W/encode/a.mp4" "$W/encode/b.mp4" > "$W/encode/halves.txt"
"${ff[@]}" -f concat -safe 0 -i "$W/encode/halves.txt" -c copy "$W/encode/picture.mp4"
for track in mix instrumental; do
  file="$V/$title.mp4"
  if [ "$track" = instrumental ]; then file="$V/Instrumental.mp4"; fi
  "${ff[@]}" -i "$W/encode/picture.mp4" -i "$src/$track.wav" -map 0:v -map 1:a -c:v copy -c:a aac -ar 48000 -b:a 320k \
    -movflags +faststart "$file"
done
cp "$src/live.wav" "$V/Stems/Live.wav"
cp "$src/voice.wav" "$V/Stems/Narration.wav"
cp "$src/mix.wav" "$V/Stems/Mix.wav"
cp "$src/captions.srt" "$V/$title.srt"
cp "$src/captions.vtt" "$V/$title.vtt"
