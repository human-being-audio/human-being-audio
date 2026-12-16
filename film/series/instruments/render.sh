#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-or-later
set -eu
cd "$(dirname "$0")/../.."
cmake -S series/instruments -B build/instruments -G Ninja -DCMAKE_BUILD_TYPE=Release -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build build/instruments --parallel 4
uv run --locked --python 3.12 series/instruments/arrange.py "$@"
uv run --locked --python 3.12 series/instruments/test_scores.py "$@"
