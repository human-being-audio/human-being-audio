#!/usr/bin/env bash
# Loads the Linux plug-ins under DIR (an extracted archive or a build's artefacts) in a clean container of
# every distribution studio.json's platforms.linux names: they must run on each of runsOn with only the
# packages of platforms.linux.libraries installed, and be refused for their glibc on each of doesNotRunOn.
# The website prints those lists as the plug-ins' Linux requirements.
#   linux-distros.sh DIR
set -euo pipefail
dir=$(cd "$1" && pwd)
repo=$(cd "$(dirname "$0")/../.." && pwd)
runtime="$repo/factory/release/linux_runtime.py"
packages=$(python3 "$runtime" packages | tr '\n' ' ')
while IFS=$'\t' read -r -u 3 expect image name; do
    echo "::group::$name ($image), expecting it $expect"
    # Docker Hub drops a pull now and then: one failed main's build on 2026-12-07 with nothing wrong in the commit.
    for attempt in 1 2 3; do
        docker pull --quiet --platform linux/amd64 "$image" > /dev/null && break
        if [[ $attempt == 3 ]]; then
            echo "Couldn't pull $image in three tries: Docker Hub's fault or the network's, not the plug-ins'." >&2
            exit 1
        fi
        sleep $((attempt * 10))
    done
    # --platform lets an arm64 machine run the same check under emulation.
    docker run --rm --platform linux/amd64 -e DEBIAN_FRONTEND=noninteractive -e PACKAGES="$packages" \
        -e EXPECT="$expect" -e NAME="$name" -v "$repo:/repo:ro" -v "$dir:/plugins:ro" "$image" bash -c '
        set -euo pipefail
        # A mirror fails a whole apt run now and then, past its own retries: exit 100 failed a merge-queue
        # build on 2026-12-09 with nothing wrong in the commit. apt-get update only warns, and exits 0, when it
        # reaches no mirror, leaving a fresh container with no package lists: each try updates again first.
        thrice() {
            local attempt
            for attempt in 1 2 3; do
                "$@" && return 0
                [[ $attempt == 3 ]] || sleep $((attempt * 10))
            done
            return 1
        }
        fetch() {
            apt-get -o Acquire::Retries=3 update -qq &&
                apt-get -o Acquire::Retries=3 install -y -qq --no-install-recommends "$@" > /dev/null
        }
        plain=(python3)
        alternatives=()
        for choice in $PACKAGES; do
            if [[ $choice == *"|"* ]]; then
                alternatives+=("$choice")
            else
                plain+=("$choice")
            fi
        done
        thrice fetch "${plain[@]}"
        for choice in "${alternatives[@]+"${alternatives[@]}"}"; do
            for package in ${choice//|/ }; do
                if apt-get -o Acquire::Retries=3 install -y -qq --no-install-recommends "$package" > /dev/null 2>&1; then
                    continue 2
                fi
            done
            echo "$NAME has none of $choice" >&2
            exit 1
        done
        python3 /repo/factory/release/linux_runtime.py load --expect "$EXPECT" "$NAME" /plugins'
    echo "::endgroup::"
done 3< <(python3 "$runtime" distros)
