#!/bin/bash
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
set -eu
cd "$(dirname "$0")"
blender="${BLENDER:-/Applications/Blender.app/Contents/MacOS/Blender}"
if [[ $# == 0 ]]; then
    for slug in pole-field tract-form cutline lumenverb; do
        "$blender" -b --factory-startup --python-exit-code 1 -t 1 -P render.py -- "$slug" abc
    done
else
    "$blender" -b --factory-startup --python-exit-code 1 -t 1 -P render.py -- "$@"
fi
