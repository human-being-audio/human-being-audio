#!/bin/zsh
# Grab lossless stills while a take plays: every ~0.3 s a still of the plug-in window (p-<time>.png),
# and every third pass a composite of all of Live's windows (f-<time>.png). Writes DONE when finished.
# Usage: snaploop.sh <out-dir> <seconds> <plug-in window title prefix, e.g. "Kick Stencil/"> [bundle-id]
set -u
out=$1; secs=$2; title=$3; bundle=${4:-com.ableton.live}
bin=${HBA_MEDIA_BIN:-${HBA_MEDIA_HOME:-$HOME/.cache/hba-media}/bin}
mkdir -p "$out"
end=$(( $(date +%s) + secs )); i=0
while [ $(date +%s) -lt $end ]; do
  t=$(python3 -c 'import time;print(f"{time.time():.2f}")')
  "$bin/snap" "$bundle" "$out/p-$t.png" "$title" >/dev/null 2>&1
  if [ $((i % 3)) -eq 0 ]; then "$bin/snap" "$bundle" "$out/f-$t.png" >/dev/null 2>&1; fi
  i=$((i+1)); sleep 0.3
done
echo done > "$out/DONE"
