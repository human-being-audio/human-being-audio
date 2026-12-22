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

# What a distribution's container installs before it can load anything: python3 and the libraries.
install='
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
    done'

# The packages are the same for every product, and pulling and installing them is nearly all of the check's time.
# So the container that installed them is kept as an image, and every later product on the machine only loads its
# plug-ins in a fresh container of it. The image is named for what went into it and for the week: a machine that
# keeps its images still meets a package a distribution has renamed.
key=$(printf '%s\n%s\n%s\n' "$packages" "$install" "$(date -u +%G-%V)" | cksum | cut -d ' ' -f 1)
tmp_dir=$(mktemp -d)
prep_containers=()
cleanup() {
    local c
    for c in "${prep_containers[@]+"${prep_containers[@]}"}"; do
        docker rm -f "$c" > /dev/null 2>&1 || true
    done
    rm -rf "$tmp_dir"
}
trap cleanup EXIT

prepare() {
    local image=$1 name=$2 prepared=$3 container=$4 attempt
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
    docker run --name "$container" --platform linux/amd64 -e DEBIAN_FRONTEND=noninteractive \
        -e PACKAGES="$packages" -e NAME="$name" "$image" bash -c "$install"
    docker commit "$container" "$prepared" > /dev/null
    docker rm "$container" > /dev/null
}

expects=()
images=()
names=()
prepared_tags=()
distros=$(python3 "$runtime" distros)
while IFS=$'\t' read -r expect image name; do
    expects+=("$expect")
    images+=("$image")
    names+=("$name")
    prepared_tags+=("hba-linux-requirements:${image//[:\/]/-}-$key")
done <<< "$distros"

# Prepare missing distribution images concurrently so the first product on a fresh runner pays one pull+apt latency
# instead of four in sequence.
pids=()
need_prepare=()
for ((i = 0; i < ${#images[@]}; i++)); do
    if docker image inspect "${prepared_tags[$i]}" > /dev/null 2>&1; then
        need_prepare+=(0)
        pids+=("")
    else
        need_prepare+=(1)
        container="hba-linux-requirements-$$-$i"
        prep_containers+=("$container")
        prepare "${images[$i]}" "${names[$i]}" "${prepared_tags[$i]}" "$container" \
            > "$tmp_dir/prep-$i.out" 2> "$tmp_dir/prep-$i.err" &
        pids+=("$!")
    fi
done

prep_failed=0
for ((i = 0; i < ${#images[@]}; i++)); do
    if [[ ${need_prepare[$i]} == 1 ]]; then
        rc=0
        wait "${pids[$i]}" || rc=$?
        if [[ $rc != 0 ]]; then
            echo "::group::${names[$i]} (${images[$i]}), prepare failed"
            cat "$tmp_dir/prep-$i.out"
            cat "$tmp_dir/prep-$i.err" >&2
            echo "::endgroup::"
            prep_failed=$rc
        fi
    fi
done
if [[ $prep_failed != 0 ]]; then
    exit "$prep_failed"
fi

# Last week's image, or one of an older package list, is never used again. Pruned once after parallel prepares finish.
if [[ ${#prep_containers[@]} -gt 0 ]]; then
    docker images --format '{{.Repository}}:{{.Tag}}' hba-linux-requirements | while read -r old; do
        for ((i = 0; i < ${#prepared_tags[@]}; i++)); do
            prepared="${prepared_tags[$i]}"
            if [[ $old == "${prepared%-*}-"* && $old != "$prepared" ]]; then
                docker rmi "$old" > /dev/null || true
            fi
        done
    done
fi

for ((i = 0; i < ${#images[@]}; i++)); do
    echo "::group::${names[$i]} (${images[$i]}), expecting it ${expects[$i]}"
    if [[ ${need_prepare[$i]} == 0 ]]; then
        echo "${names[$i]}'s packages are already installed on this machine (${prepared_tags[$i]})"
    else
        cat "$tmp_dir/prep-$i.out"
        cat "$tmp_dir/prep-$i.err" >&2
    fi
    docker run --rm --platform linux/amd64 -v "$repo:/repo:ro" -v "$dir:/plugins:ro" "${prepared_tags[$i]}" \
        python3 /repo/factory/release/linux_runtime.py load --expect "${expects[$i]}" "${names[$i]}" /plugins
    echo "::endgroup::"
done
