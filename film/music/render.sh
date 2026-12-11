#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-or-later
set -eu
cd "$(dirname "$0")"

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build build --parallel 4
uv run --isolated --python 3.12 --with-requirements requirements.txt score.py
uv run --isolated --python 3.12 --with-requirements requirements.txt test_score.py
