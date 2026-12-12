#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-or-later
set -eu
cd "$(dirname "$0")/../.."
cmake -S series/instruments -B build/instruments -G Ninja -DCMAKE_BUILD_TYPE=Release -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build build/instruments --parallel 4
.venv/bin/python series/instruments/arrange.py "$@"
.venv/bin/python series/instruments/test_scores.py "$@"
