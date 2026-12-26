#!/bin/bash
# One line naming everything a hosted runner brings to a payload build that the release tag does not pin: its image,
# which holds Xcode, Visual Studio, CMake and Homebrew's index, the Node that writes the manual and, on Ubuntu, every
# installed package, the compiler among them. bundle.yml packs it with each payload and keeps a payload an earlier
# bundle built only where this prints the same line. Run it once a job's packages are installed.
set -euo pipefail
if [[ -z ${ImageOS:-} || -z ${ImageVersion:-} ]]; then
  echo "No ImageOS or ImageVersion: this is not a GitHub-hosted runner, so nothing names its toolchain" >&2
  exit 1
fi
line="$ImageOS $ImageVersion, node $(node --version)"
if [[ $RUNNER_OS == Linux ]]; then
  packages=$(dpkg-query -W -f '${db:Status-Abbrev} ${Package} ${Architecture} ${Version}\n' | LC_ALL=C sort)
  # The line carries only their hash, so the job's log is where two runs' packages can be compared.
  { echo "::group::Installed packages"; echo "$packages"; echo "::endgroup::"; } >&2
  line+=", packages $(echo "$packages" | sha256sum | cut -d' ' -f1)"
fi
echo "$line"
