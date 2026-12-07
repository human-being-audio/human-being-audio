#!/bin/bash
# Installs Ubuntu packages for a CI job. Only the download is cut off and tried again: it is what hangs on a mirror
# (one held a pull request's checks to the job's 45-minute limit, 2026-12-07), and one cut off resumes where it
# stopped. The install itself is never cut off: a limit on the whole command killed dpkg part-way when a mirror at
# 220 kB/s outlasted it, and nothing would install after that. The step's own timeout bounds the rest.
set -u
get=(env DEBIAN_FRONTEND=noninteractive apt-get -o Acquire::Retries=3 -o Acquire::http::Timeout=30 -o Acquire::https::Timeout=30)
fetched=
for attempt in 1 2 3; do
    if sudo timeout 90 "${get[@]}" update -qq &&
        sudo timeout 300 "${get[@]}" install -y --no-install-recommends --download-only "$@"; then
        fetched=1
        break
    fi
    echo "apt-get did not fetch the packages in time (attempt $attempt of 3); what it has is kept" >&2
done
[ -n "$fetched" ] || exit 1
sudo "${get[@]}" install -y --no-install-recommends --no-download "$@"
