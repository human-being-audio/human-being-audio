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
set -u
get=(env DEBIAN_FRONTEND=noninteractive apt-get -o Acquire::Retries=3 -o Acquire::http::Timeout=30 -o Acquire::https::Timeout=30)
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
sudo "${get[@]}" install -y --no-install-recommends --no-download "$@"
