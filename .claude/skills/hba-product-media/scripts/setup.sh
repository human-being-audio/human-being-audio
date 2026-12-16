#!/bin/zsh
# One-time (idempotent) setup: compiles the ScreenCaptureKit recorders and makes a Python venv with numpy
# and Pillow. Everything lands in ~/.cache/hba-media (override with HBA_MEDIA_HOME), never in /tmp, so a
# reboot doesn't wipe it.
set -eu
home=${HBA_MEDIA_HOME:-$HOME/.cache/hba-media}
here=${0:A:h}
mkdir -p "$home/bin"
for tool in rec snap; do
  if [ ! -x "$home/bin/$tool" ] || [ "$here/capture/$tool.swift" -nt "$home/bin/$tool" ]; then
    swiftc -O "$here/capture/$tool.swift" -o "$home/bin/$tool"
  fi
done
if [ ! -x "$home/venv/bin/python" ]; then
  python3 -m venv "$home/venv"
  "$home/venv/bin/pip" install -q numpy==2.5.5 pillow==13.0.0
fi
for t in ffmpeg cwebp node; do command -v $t >/dev/null || echo "missing: $t (brew install ffmpeg webp node)"; done
echo "bin: $home/bin   python: $home/venv/bin/python"
