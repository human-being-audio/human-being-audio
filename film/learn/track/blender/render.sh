#!/bin/bash
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
set -eu
cd "$(dirname "$0")"
blender="${BLENDER:-/Applications/Blender.app/Contents/MacOS/Blender}"
if [[ $# == 0 ]]; then
    for shot in 05 06 07 08; do
        "$blender" -b --factory-startup --python-exit-code 1 -t 1 -P render.py -- "$shot"
    done
else
    "$blender" -b --factory-startup --python-exit-code 1 -t 1 -P render.py -- "$@"
fi
