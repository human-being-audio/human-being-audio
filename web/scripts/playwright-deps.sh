#!/bin/bash
# Installs the Ubuntu packages Playwright's browsers need through cmake/apt-install.sh, which fetches the package lists
# again when a runner's `apt-get update` leaves none. Playwright's own `install --with-deps` and `install-deps` run a
# bare `apt-get update && apt-get install` and fail there. Playwright exports no list of the packages, and its --dry-run
# simulates the install against those same lists, so the list is read from the command `install-deps` gives sudo, with
# a stand-in sudo first on PATH. It is always the installed Playwright's own list.
#
# Run it from web/ with Playwright's browser names: bash scripts/playwright-deps.sh chromium
set -eu
if [ "$(id -u)" -eq 0 ]; then
    echo "Run this as a user with sudo: as root, Playwright runs apt-get itself instead of asking sudo." >&2
    exit 1
fi
here=$(cd "$(dirname "$0")" && pwd)
stand_in=$(mktemp -d)
trap 'rm -rf "$stand_in"' EXIT
cat >"$stand_in/sudo" <<'EOF'
#!/bin/sh
printf '%s\n' "$*" >>"$PLAYWRIGHT_SUDO_COMMAND"
EOF
chmod +x "$stand_in/sudo"
PLAYWRIGHT_SUDO_COMMAND="$stand_in/command" PATH="$stand_in:$PATH" npx --no-install playwright install-deps "$@" >/dev/null
packages=()
if [ -f "$stand_in/command" ]; then
    read -r -a packages <<<"$(grep -o 'apt-get install [^&;|]*' "$stand_in/command" | tr ' ' '\n' |
        grep -v -x -e '' -e apt-get -e install -e '-.*' | tr '\n' ' ')"
fi
if [ "${#packages[@]}" -eq 0 ]; then
    echo "playwright install-deps $* gave sudo no apt-get install. Off Linux it installs nothing; on Linux, read how" \
        "installDependenciesLinux in node_modules/playwright-core/lib/coreBundle.js installs now, and read the" \
        "packages from there." >&2
    exit 1
fi
echo "Playwright's packages for $*: ${packages[*]}"
bash "$here/../../cmake/apt-install.sh" "${packages[@]}"
