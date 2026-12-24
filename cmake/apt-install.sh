#!/bin/bash
# Installs Ubuntu packages for a CI job. Only the download is cut off and tried again: it is what hangs on a mirror
# (one held a pull request's checks to the job's 45-minute limit, 2026-12-07), and one cut off resumes where it
# stopped. The install itself is never cut off: a limit on the whole command killed dpkg part-way when a mirror at
# 220 kB/s outlasted it, and nothing would install after that. The step's own timeout bounds the rest.
#
# A runner's `apt-get update` can succeed with no package lists, and trying again at once only reads the same empty
# lists, so a failed attempt waits, deletes them and fetches again. The second reads archive.ubuntu.com and nothing
# else: apt leaves a mirror that fails, never one that is slow, and with both listed an update waits for both (three
# release builds failed on 2026-12-24 after the archive had sent every list in 9 s). The third asks the runner's own
# sources again. The update's exit status is ignored and the download decides: apt-get update fails when any one
# repository of the image refuses its index (packages.microsoft.com answered 403 on 2026-12-10), though every package
# a job installs comes from Ubuntu's own archive.
#
# With HBA_APT_CACHE set (.github/actions/apt-packages), the packages' .deb files and the lists they were chosen from
# are kept in that folder, which main's Actions cache restores. When it holds every package the job needs, the install
# reads those lists, from whichever sources they came, and neither updates nor downloads. When it does not, the install fetches as above into the folder,
# for main to save under the key `--cache-key <name> <packages>` prints: the image, the packages, the image's apt
# sources and this script, so a new image or a changed list starts a new key.
set -u
if [ "${1:-}" = --cache-key ]; then
    name=$2
    shift 2
    # GitHub's images set ImageOS and ImageVersion; elsewhere the packages are fetched every time.
    if [ -z "${ImageOS:-}" ] || [ -z "${ImageVersion:-}" ]; then
        echo "No ImageOS or ImageVersion: the packages are fetched without a cache" >&2
        echo "key="
        exit 0
    fi
    hash=$({
        echo "$ImageVersion"
        dpkg --print-architecture
        printf '%s\n' "$@" | sort -u
        cat /etc/apt/sources.list /etc/apt/sources.list.d/* 2>/dev/null
        cat "$0"
    } | sha256sum | cut -d' ' -f1)
    echo "key=apt-$ImageOS-$name-$hash"
    exit 0
fi
# needrestart would restart the runner's services after each upgraded library, and dpkg would sync every file it
# writes: neither matters on a machine that lives for one job.
get=(env DEBIAN_FRONTEND=noninteractive NEEDRESTART_SUSPEND=1 apt-get -o Acquire::Retries=3 -o Acquire::http::Timeout=30
    -o Acquire::https::Timeout=30 -o Dpkg::Options::=--force-unsafe-io)
cache=${HBA_APT_CACHE:-}
if [ -n "$cache" ]; then
    # The folder is the runner user's, for the cache actions to read and write; apt's download user can't enter it.
    get+=(-o "Dir::Cache::Archives=$cache/archives" -o APT::Sandbox::User=root)
    mkdir -p "$cache/archives/partial" "$cache/lists"
fi
# What the archive's own server offers, for apt to read in place of the machine's sources, which stay as they are.
archive=("${get[@]}")
codename=$(sed -n 's/^VERSION_CODENAME=//p' "${HBA_OS_RELEASE:-/etc/os-release}" 2>/dev/null)
if [ -n "$codename" ]; then
    parts=$(mktemp -d)
    trap 'rm -rf "$parts"' EXIT
    chmod 755 "$parts"
    printf 'Types: deb\nURIs: http://archive.ubuntu.com/ubuntu/\nSuites: %s %s-updates %s-security\nComponents: main restricted universe multiverse\nSigned-By: /usr/share/keyrings/ubuntu-archive-keyring.gpg\n' \
        "$codename" "$codename" "$codename" >"$parts/archive.sources"
    archive+=(-o Dir::Etc::sourcelist=/dev/null -o "Dir::Etc::sourceparts=$parts")
fi
# `apt` from here on: the runner's own sources, or the archive's.
from() {
    apt=("${get[@]}")
    if [ "$1" = archive ]; then apt=("${archive[@]}"); fi
}
if [ -n "$cache" ] && [ -n "$(ls -A "$cache/lists")" ]; then
    sudo cp "$cache"/lists/* /var/lib/apt/lists/
    for sources in runner archive; do
        from "$sources"
        if sudo "${apt[@]}" install -y -qq --no-install-recommends --no-download --download-only "$@" >/dev/null 2>&1; then
            echo "Every package is in the cache: installing from its lists with --no-download, without an update"
            sudo "${apt[@]}" install -y --no-install-recommends --no-download "$@"
            exit
        fi
    done
    echo "The cache does not hold every package: fetching them" >&2
fi
fetched=
for sources in runner archive runner; do
    from "$sources"
    if [ -n "$fetched" ]; then
        sleep 10
        sudo rm -rf /var/lib/apt/lists/*
    fi
    sudo timeout 90 "${apt[@]}" update -q || echo "apt-get update reported an error; the download decides" >&2
    if sudo timeout 300 "${apt[@]}" install -y --no-install-recommends --download-only "$@"; then
        fetched=yes
        break
    fi
    fetched=no
    echo "apt-get could not fetch the packages from the $sources's sources" >&2
done
[ "$fetched" = yes ] || exit 1
if [ -n "$cache" ]; then
    rm -rf "$cache/lists"
    mkdir "$cache/lists"
    sudo find /var/lib/apt/lists -maxdepth 1 -type f ! -name lock -exec cp -t "$cache/lists" {} +
fi
sudo "${apt[@]}" install -y --no-install-recommends --no-download "$@" || exit
if [ -n "$cache" ]; then
    sudo rm -rf "$cache/archives/partial" "$cache/archives/lock"
    sudo chown -R "$(id -u):$(id -g)" "$cache"
fi
