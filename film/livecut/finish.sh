#!/bin/bash
# Run from film/ with T set to the capture directory and V to the delivery folder.
set -eu
: "${T:?}" "${V:?}"
mkdir -p "$V" "$T/encode"
ff=(ffmpeg -nostdin -v error -xerror -y)
rmotion=(./node_modules/.bin/remotion)
case "${1:-livecut}" in
  livecut)
    src=public/lc3
    title="Livecut Redux 3.0"
    slug=livecut-redux
    film=Livecut3
    poster=LivecutPoster
    frames=336
    still=0125
    ;;
  hx)
    src=public/hx
    title=HBA-3X12
    slug=hba-3x12
    film=HBA-3X12
    poster=HarmonicsPoster
    frames=420
    still=0134
    ;;
  *) echo "Expected livecut or hx" >&2; exit 1 ;;
esac
master="$V/$title.mp4"
site=../web/public/media/$slug/$slug-demo
color=(-pix_fmt yuv420p -colorspace bt709 -color_primaries bt709 -color_trc bt709 -color_range tv)
if [ -s "$T/machine/0$frames.png" ]; then
"${ff[@]}" -framerate 30 -i "$T/machine/%04d.png" -frames:v "$frames" -vf scale=out_color_matrix=bt709 -c:v libx264 -crf 12 -preset fast "${color[@]}" "$src/machine.mp4"
"${ff[@]}" -i "$T/machine/$still.png" -q:v 1 "$src/machine.jpg"
fi
"${rmotion[@]}" still "$poster" "$T/poster.png" --log=error
"${ff[@]}" -i "$T/poster.png" -q:v 2 "$V/Thumbnail.jpg"
cwebp -quiet -m 5 -q 90 -sharp_yuv "$T/poster.png" -o "$site-poster.webp"
"${rmotion[@]}" render "$film" "$T/picture.mp4" --image-format=jpeg --jpeg-quality=98 --color-space=bt709 --crf=14 --x264-preset=fast --muted --concurrency=6 --gl=angle --is-production=false
for track in mix instrumental; do
  file="$master"
  if [ "$track" = instrumental ]; then file="$V/Instrumental.mp4"; fi
  "${ff[@]}" -i "$T/picture.mp4" -i "$src/$track.wav" -map 0:v -map 1:a -c:v copy -c:a aac -ar 48000 -b:a 320k -movflags +faststart "$file"
done
cp "$src/captions.srt" "$V/$title.srt"
cp "$src/captions.vtt" "$site.vtt"
encode() {
  local ext="$1"
  local -a args=( -i "$master" -map 0:v -threads 6 -g 84 "${color[@]}" -passlogfile "$T/encode/$ext" )
  local -a audio=( -map 1:a -b:a 160k )
  if [ "$ext" = mp4 ]; then
    args+=( -c:v libx264 -preset medium -profile:v high -level:v 4.1 -b:v 915k )
    audio+=( -c:a aac -movflags +faststart )
  else
    args+=( -c:v libvpx-vp9 -deadline good -cpu-used 4 -tile-columns 2 -row-mt 1 -b:v 905k )
    audio+=( -c:a libopus )
  fi
  "${ff[@]}" "${args[@]}" -pass 1 -an -f null -
  "${ff[@]}" -i "$master" -i "$src/mix.wav" "${args[@]:2}" -pass 2 "${audio[@]}" "$T/encode/demo.$ext"
  test "$(wc -c < "$T/encode/demo.$ext")" -lt 12582912
  mv "$T/encode/demo.$ext" "$site.$ext"
}
encode webm &
webm=$!
encode mp4
wait "$webm"
