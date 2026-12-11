#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build ../public/metal
blender="${BLENDER:-/Applications/Blender.app/Contents/MacOS/Blender}"
python3 -m unittest test_shots
if [[ $# -eq 0 ]]; then
    set -- hook rise drop tunnel thumb
fi
for shot in "$@"; do
    "$blender" --background --factory-startup --python-exit-code 1 -t 4 -P studio.py -- "$shot"
    if [[ "$shot" == thumb || "$shot" == *,* ]]; then continue; fi
    count=$(python3 -c 'import sys, shots; print(shots.FRAMES[sys.argv[1]])' "$shot")
    ffmpeg -hide_banner -loglevel warning -y -framerate 30 -i "build/$shot-%04d.png" \
        -frames:v "$count" \
        -vf 'scale=in_range=full:out_range=tv:out_color_matrix=bt709,setparams=range=tv:colorspace=bt709:color_primaries=bt709:color_trc=bt709' \
        -pix_fmt yuv420p -c:v libx264 -crf 12 -threads 4 -preset fast -g 30 \
        -color_range tv -colorspace bt709 -color_primaries bt709 -color_trc bt709 \
        -movflags +faststart "build/$shot.mp4"
    frames=$(ffprobe -v error -select_streams v:0 -count_frames -of csv=p=0 \
        -show_entries stream=nb_read_frames "build/$shot.mp4")
    if [[ "$frames" != "$count" ]]; then
        echo "$shot has $frames frames, expected $count" >&2
        exit 1
    fi
    colour=$(ffprobe -v error -select_streams v:0 -of csv=p=0 \
        -show_entries stream=color_range,color_space,color_primaries,color_transfer "build/$shot.mp4")
    if [[ "$colour" != tv,bt709,bt709,bt709 ]]; then
        echo "$shot colour is $colour, expected limited-range Rec. 709" >&2
        exit 1
    fi
    mv "build/$shot.mp4" "../public/metal/$shot.mp4"
done
