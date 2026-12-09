#!/bin/zsh
# Start one take: record Live's windows + audio for <seconds> and grab stills alongside, both in the
# background, so the caller can press Play right after. Writes <takes>/<name>.mov/.wav/.log and
# <stills>/<name>/. The take is finished when the log has REC_CLOSED and <stills>/<name>/DONE exists.
# Usage: take.sh <work-dir> <name> <seconds> <plug-in window title prefix>
set -u
work=$1; name=$2; secs=$3; title=$4
bin=${HBA_MEDIA_BIN:-${HBA_MEDIA_HOME:-$HOME/.cache/hba-media}/bin}
here=${0:A:h}
mkdir -p "$work/takes" "$work/stills/$name"
( "$bin/rec" com.ableton.live "$secs" "$work/takes/$name.mov" 60 > "$work/takes/$name.log" 2>&1 & )
( "$here/snaploop.sh" "$work/stills/$name" $(( secs - 2 )) "$title" > /dev/null 2>&1 & )
sleep 1.5
echo "recording $name for ${secs}s -> $work/takes/$name.mov"
