#!/bin/bash
# Installs Ubuntu packages for a CI job. Only the download is cut off and tried again: it is what hangs on a mirror
# (one held a pull request's checks to the job's 45-minute limit, 2026-12-07), and one cut off resumes where it
# stopped. The install itself is never cut off: a limit on the whole command killed dpkg part-way when a mirror at
# 220 kB/s outlasted it, and nothing would install after that. The step's own timeout bounds the rest.
#
# On 2026-12-09 `apt-get update` also came back in a second with no error and no package lists, so every package was
# "unable to locate", three times in a fifth of a second, and six jobs failed that day. So a failed attempt starts
# again from empty lists after a pause, the last adds archive.ubuntu.com beside the runner's own mirror, and the update
# says what it fetched. Failing the update on any index it could not fetch would fail every job while one of the
# image's other repositories is down.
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
    if sudo timeout 90 "${get[@]}" update -q &&
        sudo timeout 300 "${get[@]}" install -y --no-install-recommends --download-only "$@"; then
        fetched=1
        break
    fi
    echo "apt-get could not fetch the packages (attempt $attempt of 3)" >&2
done
[ -n "$fetched" ] || exit 1
sudo "${get[@]}" install -y --no-install-recommends --no-download "$@"
