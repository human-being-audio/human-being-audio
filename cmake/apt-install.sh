#!/bin/bash
# Installs Ubuntu packages for a CI job. Only the download is cut off and tried again: it is what hangs on a mirror
# (one held a pull request's checks to the job's 45-minute limit, 2026-12-07), and one cut off resumes where it
# stopped. The install itself is never cut off: a limit on the whole command killed dpkg part-way when a mirror at
# 220 kB/s outlasted it, and nothing would install after that. The step's own timeout bounds the rest.
#
# A runner's `apt-get update` can succeed with no package lists, and trying again at once only reads the same empty
# lists, so a failed attempt waits, deletes them and fetches again, and the last adds archive.ubuntu.com beside the
# runner's own mirror. The update's exit status is ignored and the download decides: apt-get update fails when any one
# repository of the image refuses its index (packages.microsoft.com answered 403 on 2026-12-10), though every package
# a job installs comes from Ubuntu's own archive.
#
# With HBA_APT_CACHE set (.github/actions/apt-packages), the packages' .deb files and the lists they were chosen from
# are kept in that folder, which main's Actions cache restores. When it holds every package the job needs, the install
# reads those lists and neither updates nor downloads. When it does not, the install fetches as above into the folder,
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
    if [ -n "$(ls -A "$cache/lists")" ]; then
        sudo cp "$cache"/lists/* /var/lib/apt/lists/
        if sudo "${get[@]}" install -y -qq --no-install-recommends --no-download --download-only "$@" >/dev/null 2>&1; then
            echo "Every package is in the cache: installing from its lists with --no-download, without an update"
            exec sudo "${get[@]}" install -y --no-install-recommends --no-download "$@"
        fi
        echo "The cache does not hold every package: fetching them" >&2
    fi
fi
fetched=
for attempt in 1 2 3; do
    if [ "$attempt" -gt 1 ]; then
        sleep $(((attempt - 1) * 10))
        sudo rm -rf /var/lib/apt/lists/*
    fi
    if [ "$attempt" -eq 3 ] && [ -r /etc/os-release ]; then
        # shellcheck source=/dev/null
        codename=$(. /etc/os-release && echo "${VERSION_CODENAME:-}")
        if [ -n "$codename" ]; then
            printf 'Types: deb\nURIs: http://archive.ubuntu.com/ubuntu/\nSuites: %s %s-updates %s-security\nComponents: main restricted universe multiverse\nSigned-By: /usr/share/keyrings/ubuntu-archive-keyring.gpg\n' \
                "$codename" "$codename" "$codename" | sudo tee /etc/apt/sources.list.d/hba-archive.sources >/dev/null
        fi
    fi
    sudo timeout 90 "${get[@]}" update -q || echo "apt-get update reported an error; the download decides" >&2
    if sudo timeout 300 "${get[@]}" install -y --no-install-recommends --download-only "$@"; then
        fetched=1
        break
    fi
    echo "apt-get could not fetch the packages (attempt $attempt of 3)" >&2
done
[ -n "$fetched" ] || exit 1
if [ -n "$cache" ]; then
    rm -rf "$cache/lists"
    mkdir "$cache/lists"
    sudo find /var/lib/apt/lists -maxdepth 1 -type f ! -name lock -exec cp -t "$cache/lists" {} +
fi
sudo "${get[@]}" install -y --no-install-recommends --no-download "$@" || exit
if [ -n "$cache" ]; then
    sudo rm -rf "$cache/archives/partial" "$cache/archives/lock"
    sudo chown -R "$(id -u):$(id -g)" "$cache"
fi
