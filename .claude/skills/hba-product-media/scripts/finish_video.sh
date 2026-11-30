#!/bin/zsh
# Master and encode a cut: loudness to -15.5 LUFS integrated, true peak held under -1 dBTP by a 4x-oversampled
# limiter, then H.264/AAC MP4 and VP9/Opus WebM. If an encode is over the site's 12 MiB budget it is redone
# one quality step down (CRF 21 -> 23, 34 -> 37).
# Usage: finish_video.sh <work dir> <slug>      ->  <work>/edit/out/<slug>-demo.mp4 / .webm
set -eu
out="${1/#\~/$HOME}/edit/out"; slug=$2
cd "$out"
lufs() { ffmpeg -hide_banner -nostats -i "$1" -af ebur128 -f null - 2>&1 | grep 'I:' | tail -1 | awk '{print $2}'; }
I=$(lufs master-raw.wav); G=$(echo "-15.5 - ($I)" | bc)
echo "raw $I LUFS"
# The limiter eats some loudness on spiky material (kicks, breaks), so measure after limiting and correct.
for pass in 1 2 3 4 5; do
  ffmpeg -hide_banner -loglevel error -y -i master-raw.wav \
    -af "volume=${G}dB,aresample=192000,alimiter=limit=0.72:attack=1:release=40:level=disabled,aresample=48000" \
    -c:a pcm_f32le master.wav
  L=$(lufs master.wav)
  echo "pass $pass: gain ${G} dB -> $L LUFS"
  [ $(echo "($L + 15.5)^2 < 0.09" | bc) -eq 1 ] && break
  G=$(echo "$G + 1.4 * (-15.5 - ($L))" | bc)
done
ffmpeg -hide_banner -nostats -i master.wav -af ebur128=peak=true -f null - 2>&1 | grep -E "I:|Peak:" | tail -2
budget=$((12 * 1024 * 1024))
for crf in 21 23; do
  ffmpeg -hide_banner -loglevel error -y -i master.mov -i master.wav -map 0:v -map 1:a -c:v libx264 -preset slow \
    -crf $crf -tune animation -profile:v high -level 4.1 -pix_fmt yuv420p -g 60 -color_primaries bt709 \
    -color_trc bt709 -colorspace bt709 -c:a aac_at -b:a 160k -ar 48000 -movflags +faststart -shortest "$slug-demo.mp4"
  [ $(stat -f %z "$slug-demo.mp4") -le $budget ] && break
done
for crf in 34 37; do
  ffmpeg -hide_banner -loglevel error -y -i master.mov -i master.wav -map 0:v -map 1:a -c:v libvpx-vp9 -crf $crf \
    -b:v 0 -row-mt 1 -tile-columns 2 -deadline good -cpu-used 2 -g 60 -pix_fmt yuv420p -color_primaries bt709 \
    -color_trc bt709 -colorspace bt709 -c:a libopus -b:a 128k -shortest "$slug-demo.webm"
  [ $(stat -f %z "$slug-demo.webm") -le $budget ] && break
done
for f in "$slug-demo.mp4" "$slug-demo.webm"; do
  s=$(stat -f %z "$f"); d=$(ffprobe -v error -show_entries format=duration -of csv=p=0 "$f")
  echo "$f  $(( s / 1024 )) KiB  ${d} s  $([ $s -le $budget ] && echo ok || echo OVER-BUDGET)"
done
