#!/bin/bash
# Installs Ubuntu packages for a CI job, cutting off an apt-get that hangs and trying again. The install takes half
# a minute; one that hung on a mirror held a pull request's checks to the job's 45-minute limit (2026-12-07).
set -u
for attempt in 1 2 3; do
    if sudo timeout 60 apt-get -o Acquire::Retries=3 update -qq &&
        sudo timeout 180 apt-get -o Acquire::Retries=3 install -y --no-install-recommends "$@"; then
        exit 0
    fi
    echo "apt-get failed or hung (attempt $attempt of 3)" >&2
    # An install cut off part-way leaves packages unconfigured.
    sudo dpkg --configure -a || true
done
exit 1
