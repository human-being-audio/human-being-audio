#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs auval on Audio Units that are built but not installed.
#   auval.sh COMPONENT...
# macOS finds an Audio Unit only where it is installed, so each is copied to the user's Components folder for its run.
# A copy already there is put back afterwards, whatever happens, so this is safe on a Mac that plays the plug-in.
set -euo pipefail
folder="$HOME/Library/Audio/Plug-Ins/Components"
installed=""
aside=$(mktemp -d)

rescan() { # exit 1 means the registrar was not running
    pkill -9 -x -u "$UID" AudioComponentRegistrar || [ "$?" -eq 1 ]
}
put_back() {
    if [[ -n $installed ]]; then
        rm -rf "$installed"
        if [[ -e "$aside/${installed##*/}" ]]; then
            mv "$aside/${installed##*/}" "$installed"
        fi
        installed=""
        rescan
    fi
}
trap 'put_back; rmdir "$aside"' EXIT

mkdir -p "$folder"
for component in "$@"; do
    component=${component%/}
    name=${component##*/}
    plist="$component/Contents/Info.plist"
    if [[ ! -f $plist ]]; then
        echo "::error::There is no Audio Unit at $component" >&2
        exit 1
    fi
    if [[ -e "/Library/Audio/Plug-Ins/Components/$name" ]]; then
        echo "::error::$name is installed for every user in /Library, and macOS may check that copy instead" >&2
        exit 1
    fi
    if [[ -e "$folder/$name" ]]; then
        mv "$folder/$name" "$aside/$name"
    fi
    installed="$folder/$name"
    cp -R "$component" "$installed"
    rescan
    auval -strict -v "$(plutil -extract AudioComponents.0.type raw -o - "$plist")" \
        "$(plutil -extract AudioComponents.0.subtype raw -o - "$plist")" \
        "$(plutil -extract AudioComponents.0.manufacturer raw -o - "$plist")"
    put_back
done
