#!/bin/sh
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
set -eu
cd "$(dirname "$0")"

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCPM_SOURCE_CACHE="$HOME/.cache/CPM"
cmake --build build --parallel 4
uv run --isolated --python 3.12 --with-requirements requirements.txt score.py
uv run --isolated --python 3.12 --with-requirements requirements.txt test_score.py
