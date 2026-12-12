#!/bin/bash
# SPDX-License-Identifier: AGPL-3.0-or-later
set -eu
cd "$(dirname "$0")"
blender="${BLENDER:-/Applications/Blender.app/Contents/MacOS/Blender}"
if [[ $# == 0 ]]; then
    for slug in pole-field tract-form cutline aperture; do
        "$blender" -b --factory-startup --python-exit-code 1 -t 1 -P render.py -- "$slug" abc
    done
else
    "$blender" -b --factory-startup --python-exit-code 1 -t 1 -P render.py -- "$@"
fi
