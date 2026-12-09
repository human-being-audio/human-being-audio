#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# install.sh in every Linux archive (linux.sh and linux-bundle.sh copy it there): installs the plug-ins the
# archive holds for the user who runs it.
#   ./install.sh [PLUG-IN...]              every plug-in in the archive, or the ones named
#   ./install.sh --uninstall [PLUG-IN...]  removes what install.sh installed of them, and nothing else
# Each VST3 goes into ~/.vst3, each CLAP into ~/.clap, and the app into ~/.local/bin under its name in lower case
# with hyphens (tract-form). install.list, beside this script, names each plug-in folder, its plug-in and version.
# A receipt per plug-in in ${XDG_DATA_HOME:-~/.local/share}/Human Being Audio/installed lists what went where.
# Run as `sh install.sh`, it starts again in bash before the first line sh cannot read.
if [ -z "${BASH_VERSION:-}" ]; then exec bash "$0" "$@"; fi
set -u
shopt -s nullglob

fail() {
    echo "install.sh: $*" >&2
    exit 1
}

uninstall=0
if [[ ${1:-} == --uninstall ]]; then
    uninstall=1
    shift
fi
case ${1:-} in
    -h | --help)
        sed -n '5,6p' "$0" | sed 's/^# *//'
        exit 0
        ;;
    -*) fail "unknown option $1. Run it with no options to install, or with --uninstall." ;;
esac

here=$(cd "$(dirname "$0")" && pwd) || fail "cannot find the folder this script is in."
list="$here/install.list"
[[ -n ${HOME:-} && -d $HOME ]] || fail "HOME is not set to your home folder."
[[ $(id -u) -ne 0 ]] || fail "run it as yourself, not with sudo: it installs for the user who runs it."
[[ -f $list ]] || fail "install.list is missing beside install.sh. Extract the whole archive again."
receipts="${XDG_DATA_HOME:-$HOME/.local/share}/Human Being Audio/installed"

folders=()
names=()
versions=()
while IFS=$'\t' read -r folder name version || [[ -n ${folder:-} ]]; do
    [[ -n $folder ]] || continue
    folders+=("$folder")
    names+=("$name")
    versions+=("$version")
done < "$list"
((${#names[@]})) || fail "install.list names no plug-ins."

# The plug-ins to act on: all of them, or the ones named on the command line, in the archive's order.
chosen=()
if (($#)); then
    for wanted in "$@"; do
        found=""
        for i in "${!names[@]}"; do
            [[ ${names[i]} == "$wanted" ]] && found=$i
        done
        if [[ -z $found ]]; then
            held=$(printf '"%s", ' "${names[@]}" | sed 's/, $//')
            fail "this archive holds no plug-in called \"$wanted\". It holds $held."
        fi
        chosen+=("$found")
    done
else
    chosen=("${!names[@]}")
fi

# 0 when version $1 is newer than $2, comparing dot- and hyphen-separated parts as numbers where both are. A version
# that ends where the other goes on with a word (1.2.0 against 1.2.0-beta) is the newer: the release of that pre-release.
newer() {
    local IFS=.-
    local -a a b
    read -r -a a <<< "$1"
    read -r -a b <<< "$2"
    local i x y
    for ((i = 0; i < ${#a[@]} || i < ${#b[@]}; i++)); do
        if ((i >= ${#a[@]})) && [[ ! ${b[i]} =~ ^[0-9]+$ ]]; then return 0; fi
        if ((i >= ${#b[@]})) && [[ ! ${a[i]} =~ ^[0-9]+$ ]]; then return 1; fi
        x=${a[i]:-0}
        y=${b[i]:-0}
        if [[ $x =~ ^[0-9]+$ && $y =~ ^[0-9]+$ ]]; then
            ((10#$x > 10#$y)) && return 0
            ((10#$x < 10#$y)) && return 1
        elif [[ $x != "$y" ]]; then
            [[ $x > $y ]] && return 0
            return 1
        fi
    done
    return 1
}

# Only what install.sh puts in its three folders is ever removed, whatever a receipt says: one name directly inside
# one of them, never a folder itself (a line ending in // would otherwise name the whole folder).
ours() {
    local name
    case $1 in
        "$HOME"/.vst3/*) name=${1#"$HOME"/.vst3/} ;;
        "$HOME"/.clap/*) name=${1#"$HOME"/.clap/} ;;
        "$HOME"/.local/bin/*) name=${1#"$HOME"/.local/bin/} ;;
        *) return 1 ;;
    esac
    [[ -n $name && $name != */* && $name != . && $name != .. ]]
}

remove_receipt_paths() {
    local receipt=$1 path first=1
    while IFS= read -r path; do
        if ((first)); then
            first=0
        elif [[ -n $path ]] && ours "$path"; then
            rm -rf -- "$path" "$path.installing" || fail "could not remove $path."
        fi
    done < "$receipt"
}

# Copies $1 to $2 through a temporary name beside it, so an interrupted copy never leaves half a plug-in.
place() {
    local source=$1 target=$2
    mkdir -p "$(dirname "$target")" || fail "could not create $(dirname "$target")."
    rm -rf -- "$target.installing"
    if ! cp -R "$source" "$target.installing"; then
        rm -rf -- "$target.installing"
        fail "could not copy $source to $(dirname "$target")."
    fi
    rm -rf -- "$target" || fail "could not replace $target."
    mv "$target.installing" "$target" || fail "could not move $target into place."
}

if ((uninstall)); then
    for i in "${chosen[@]}"; do
        name=${names[i]}
        receipt="$receipts/$name.txt"
        if [[ ! -f $receipt ]]; then
            echo "$name: install.sh has not installed it, so there is nothing to remove."
            continue
        fi
        installed=$(head -n 1 "$receipt")
        remove_receipt_paths "$receipt"
        rm -f -- "$receipt" || fail "could not remove $receipt."
        echo "Removed $name ${installed#version }."
    done
    exit 0
fi

app_command=""
for i in "${chosen[@]}"; do
    folder="$here/${folders[i]}"
    name=${names[i]}
    version=${versions[i]}
    [[ -d $folder ]] || fail "the folder for $name, ${folders[i]}, is missing. Extract the whole archive again."
    sources=() targets=()
    for bundle in "$folder"/VST3/*.vst3; do
        sources+=("$bundle")
        targets+=("$HOME/.vst3/$(basename "$bundle")")
    done
    for clap in "$folder"/CLAP/*.clap; do
        sources+=("$clap")
        targets+=("$HOME/.clap/$(basename "$clap")")
    done
    apps=()
    for app in "$folder"/Standalone/*; do
        [[ -f $app ]] || continue
        apps+=("$(basename "$app" | tr '[:upper:] ' '[:lower:]-')")
        sources+=("$app")
        targets+=("$HOME/.local/bin/${apps[${#apps[@]} - 1]}")
    done
    ((${#sources[@]})) || fail "the folder for $name holds no plug-in. Extract the whole archive again."

    receipt="$receipts/$name.txt"
    old_paths=()
    if [[ -f $receipt ]]; then
        installed=$(head -n 1 "$receipt")
        installed=${installed#version }
        if [[ $installed == "$version" ]]; then
            echo "Reinstalling $name $version."
        elif newer "$installed" "$version"; then
            echo "Replacing $name $installed with $version, which is older."
        else
            echo "Replacing $name $installed with $version."
        fi
        first=1
        while IFS= read -r path; do
            if ((first)); then
                first=0
            elif [[ -n $path ]] && ours "$path"; then
                old_paths+=("$path")
            fi
        done < "$receipt"
    fi
    for target in "${targets[@]}"; do
        if [[ -e $target ]]; then
            was_ours=0
            for ((m = 0; m < ${#old_paths[@]}; m++)); do
                if [[ ${old_paths[m]} == "$target" ]]; then
                    was_ours=1
                    break
                fi
            done
            if ((!was_ours)); then
                echo "Replacing $target, which install.sh did not install."
            fi
        fi
    done

    # Record every new target (plus any old path not yet retired) before placing, so an interrupted copy leaves
    # previously working files intact until replaced and --uninstall can still remove everything installed.
    mkdir -p "$receipts" || fail "could not create $receipts."
    stale_paths=()
    for ((m = 0; m < ${#old_paths[@]}; m++)); do
        old=${old_paths[m]}
        kept=0
        for target in "${targets[@]}"; do
            if [[ $old == "$target" ]]; then
                kept=1
                break
            fi
        done
        if ((!kept)); then
            stale_paths+=("$old")
        fi
    done
    {
        echo "version $version"
        for ((m = 0; m < ${#stale_paths[@]}; m++)); do
            echo "${stale_paths[m]}"
        done
    } > "$receipt" || fail "could not write $receipt."
    for j in "${!sources[@]}"; do
        echo "${targets[j]}" >> "$receipt" || fail "could not write $receipt."
        place "${sources[j]}" "${targets[j]}"
    done
    for ((k = 0; k < ${#apps[@]}; k++)); do
        app_command=${apps[k]}
        chmod 755 "$HOME/.local/bin/$app_command" || fail "could not make $HOME/.local/bin/$app_command runnable."
    done
    if ((${#stale_paths[@]})); then
        for ((m = 0; m < ${#stale_paths[@]}; m++)); do
            old=${stale_paths[m]}
            rm -rf -- "$old" "$old.installing" || fail "could not remove $old."
        done
        {
            echo "version $version"
            printf '%s\n' "${targets[@]}"
        } > "$receipt" || fail "could not write $receipt."
    fi
    echo "Installed $name $version:"
    printf '  %s\n' "${targets[@]}"
done

echo "Rescan plug-ins in your host."
if [[ -n $app_command && :$PATH: != *":$HOME/.local/bin:"* ]]; then
    # shellcheck disable=SC2088 # the reader types ~ as shown
    echo "~/.local/bin is not on your PATH yet: log out and in again, or run the app as ~/.local/bin/$app_command."
fi
