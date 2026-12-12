#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
mkdir -p build/forms public/sessions
blender="${BLENDER:-/Applications/Blender.app/Contents/MacOS/Blender}"
if [ "$#" = 0 ]; then set -- pulse bloom fold orbit flare drift; fi
for art in "$@"; do
    "$blender" -b --factory-startup public/metal/hook.blend --python-exit-code 1 -t 4 -P series/forms.py -- "$art"
    ffmpeg -loglevel error -y -framerate 30 -i "build/forms/$art-%04d.png" -frames:v 168 \
      -vf 'scale=in_range=full:out_range=tv:out_color_matrix=bt709' -pix_fmt yuv420p -c:v libx264 \
      -threads 4 -preset fast -crf 12 -g 42 -color_range tv -colorspace bt709 -color_primaries bt709 \
      -color_trc bt709 -movflags +faststart "build/forms/$art.mp4"
    test "$(ffprobe -v error -select_streams v -of csv=p=0 -count_frames -show_entries stream=nb_read_frames "build/forms/$art.mp4")" = 168
    mv "build/forms/$art.mp4" "public/sessions/$art.mp4"
done
