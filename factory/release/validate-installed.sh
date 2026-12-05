#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs one installed plug-in through the host checks, from the repository root.
#   validate-installed.sh NAME VST3 [STANDALONE]
# macOS: auval on the Audio Unit installed as NAME, the standalone check and pluginval (VST3 and AU).
# Linux: the standalone check and pluginval, each under Xvfb with a window manager.
# A plug-in without an app (a companion, release.py plugins) skips the standalone check.
set -euo pipefail
name=$1
vst3=$2
standalone=${3:-}
release=$(cd "$(dirname "$0")" && pwd)

case "${RUNNER_OS:-}" in
macOS)
    # The runner's AU registry may predate the just-installed bundle.
    pkill -9 -x -u "$UID" AudioComponentRegistrar || [ "$?" -eq 1 ]
    plist="/Library/Audio/Plug-Ins/Components/$name.component/Contents/Info.plist"
    auval -strict -v "$(plutil -extract AudioComponents.0.type raw -o - "$plist")" \
        "$(plutil -extract AudioComponents.0.subtype raw -o - "$plist")" \
        "$(plutil -extract AudioComponents.0.manufacturer raw -o - "$plist")"
    if [[ -n $standalone ]]; then
        swift "$release/standalone-mac.swift" "$standalone"
    fi
    NAME=$name bash "$release/pluginval.sh" "$vst3"
    ;;
Linux)
    window_manager="$release/../../cmake/with-window-manager.sh"
    if [[ -n $standalone ]]; then
        xvfb-run -a "$window_manager" /usr/bin/python3 "$release/standalone-linux.py" "$standalone"
    fi
    xvfb-run -a "$window_manager" bash "$release/pluginval.sh" "$vst3"
    ;;
*)
    echo "validate-installed.sh: set RUNNER_OS to macOS or Linux" >&2
    exit 2
    ;;
esac
