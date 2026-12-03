#!/bin/bash
# Puts Ninja and ccache on a macOS CI runner's PATH.
#
# The macos-26 image ships Ninja but not ccache, and `brew install ccache` pours five bottles in every job
# (9-22 s, measured December 2026). So the first job copies Homebrew's ccache and the Homebrew libraries it
# loads into <tools>/ccache, the workflow caches that folder, and later jobs run the copy without Homebrew.
# A copy that does not run (a new runner image, say) is rebuilt and Homebrew installs ccache as before. The
# cache keeps the dead copy, though (its key was hit, so nothing is saved): the job warns, and an edit to this
# file, which the key hashes, saves a fresh one.
#
# Usage: macos-build-tools.sh <tools directory>     (macOS system bash 3.2 runs this)
set -euo pipefail

mkdir -p "${1:?usage: macos-build-tools.sh <tools directory>}"
bundle=$(cd "$1" && pwd)/ccache
export HOMEBREW_NO_AUTO_UPDATE=1 HOMEBREW_NO_INSTALL_CLEANUP=1

command -v ninja >/dev/null || brew install ninja

# Copy the ccache on the PATH into $bundle, with every library it loads from Homebrew beside it.
bundle_ccache() {
    local prefix file dep name ref copied=1
    prefix=$(brew --prefix)
    rm -rf "$bundle"
    mkdir -p "$bundle/bin" "$bundle/lib"
    cp -L "$(command -v ccache)" "$bundle/bin/ccache"
    chmod u+w "$bundle/bin/ccache"
    # Each pass points one more level of Homebrew references at the copies; a new copy needs another pass.
    while ((copied)); do
        copied=0
        for file in "$bundle/bin/ccache" "$bundle"/lib/*; do
            [[ -f $file ]] || continue
            for dep in $(otool -L "$file" | awk -v prefix="$prefix/" 'NR > 1 && index($1, prefix) == 1 { print $1 }'); do
                name=${dep##*/}
                if [[ ! -e $bundle/lib/$name ]]; then
                    cp -L "$dep" "$bundle/lib/$name"
                    chmod u+w "$bundle/lib/$name"
                    install_name_tool -id "@loader_path/$name" "$bundle/lib/$name" 2>/dev/null
                    copied=1
                fi
                ref=@loader_path/$name
                [[ $file == "$bundle/bin/ccache" ]] && ref=@executable_path/../lib/$name
                install_name_tool -change "$dep" "$ref" "$file" 2>/dev/null
            done
        done
    done
    for file in "$bundle"/lib/* "$bundle/bin/ccache"; do
        [[ -f $file ]] || continue
        # Editing a load command invalidates the bottle's signature, and arm64 macOS runs only signed code.
        codesign --force --sign - "$file" 2>/dev/null
        # A reference left behind would load today and fail in the job that restores the copy.
        if otool -L "$file" | grep -F "$prefix/"; then
            return 1
        fi
    done
    "$bundle/bin/ccache" --version >/dev/null
}

if command -v ccache >/dev/null; then
    echo "ccache: $(command -v ccache) (already installed)"
elif [[ -x $bundle/bin/ccache ]] && ("$bundle/bin/ccache" --version) >/dev/null 2>&1; then
    echo "$bundle/bin" >> "$GITHUB_PATH"
    echo "ccache: cached copy in $bundle"
else
    if [[ -e $bundle ]]; then
        echo "::warning::the cached ccache in $bundle does not run here; edit cmake/macos-build-tools.sh to save a new one"
    fi
    brew install ccache
    # Not as an `if` condition: bash ignores `set -e` inside one, and a half-made copy must not be cached.
    set +e
    (set -e; bundle_ccache)
    copied=$?
    set -e
    if ((copied == 0)); then
        echo "ccache: Homebrew's, copied to $bundle for the cache"
    else
        # Nothing to cache: the job builds with Homebrew's ccache and the next one tries again.
        rm -rf "$bundle"
        echo "::warning::could not copy Homebrew's ccache to $bundle; the next job installs it again"
    fi
fi
