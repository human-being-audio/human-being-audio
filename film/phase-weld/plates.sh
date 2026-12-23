#!/bin/zsh
# Encode finished sculpture shots with a soft bloom: plates.sh <shot ...>
cd ${0:A:h}/..
for s in $@; do
  ffmpeg -y -v error -framerate 30 -i ~/.cache/hba-media/work/phase-weld/plates/$s/%04d.png -filter_complex \
    "[0]format=gbrp,split[a][b];[b]curves=all='0/0 0.4/0 0.8/0.75 1/1',gblur=sigma=26[g];[a][g]blend=all_mode=screen:all_opacity=0.7,format=yuv420p" \
    -c:v libx264 -preset veryfast -crf 14 -g 15 -bf 0 -movflags +faststart public/pw/plate-$s.mp4 && echo "$s $(ffprobe -v error -count_packets -show_entries stream=nb_read_packets -of csv=p=0 public/pw/plate-$s.mp4)"
done
