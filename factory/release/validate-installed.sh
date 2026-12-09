#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs one installed plug-in through the host checks, from the repository root.
#   validate-installed.sh NAME VST3 [STANDALONE [CLAP]]
# macOS: auval on the Audio Unit installed as NAME, the standalone check, pluginval (VST3 and AU) and clap-validator.
# Linux: the standalone check, pluginval and clap-validator, each under Xvfb with a window manager.
# A plug-in without an app (a companion, release.py plugins) skips the standalone check, and one without a CLAP (from
# a release that predates CLAP) clap-validator.
set -euo pipefail
name=$1
vst3=$2
standalone=${3:-}
clap=${4:-}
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
    if [[ -n $clap ]]; then
        bash "$release/clap-validator.sh" "$clap"
    fi
    ;;
Linux)
    window_manager="$release/../../cmake/with-window-manager.sh"
    if [[ -n $standalone ]]; then
        xvfb-run -a "$window_manager" /usr/bin/python3 "$release/standalone-linux.py" "$standalone" "$name"
    fi
    xvfb-run -a "$window_manager" bash "$release/pluginval.sh" "$vst3"
    if [[ -n $clap ]]; then
        xvfb-run -a "$window_manager" bash "$release/clap-validator.sh" "$clap"
    fi
    ;;
*)
    echo "validate-installed.sh: set RUNNER_OS to macOS or Linux" >&2
    exit 2
    ;;
esac
