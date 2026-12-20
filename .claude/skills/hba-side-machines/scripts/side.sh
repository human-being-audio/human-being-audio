#!/bin/bash
# The founder's Windows and Ubuntu machines, from the Mac.
# Usage:
#   side.sh status                 which machines are on, and what to ask the founder when one is off
#   side.sh codex-status           check both Codex CLIs and logins without starting a thread
#   side.sh win <script.ps1>       run a PowerShell script on the Windows machine
#   side.sh ubuntu '<command>'     run a command on the Ubuntu machine with its build toolchain on PATH
set -uo pipefail

WIN_HOST=desktop-530k0jr
UBUNTU_HOST=sean-ubuntu
# ~/.ssh/config offers other keys first, and Windows' OpenSSH refuses the connection before it reaches this one.
WIN_SSH=(ssh -F /dev/null -i "$HOME/.ssh/sean_devices" -o IdentitiesOnly=yes -o BatchMode=yes
         -o ConnectTimeout=10 -o StrictHostKeyChecking=accept-new "Sean@$WIN_HOST")
UBUNTU_SSH=(ssh -o BatchMode=yes -o ConnectTimeout=10 "$UBUNTU_HOST")

quiet() {
  sed -e '/post-quantum/d' -e '/store now, decrypt later/d' -e '/pq\.html/d' -e '/^#< CLIXML/d' -e '/^<Objs /d'
}

tailscale_state() {
  local tailscale
  tailscale=$(command -v tailscale || echo /Applications/Tailscale.app/Contents/MacOS/Tailscale)
  [ -x "$tailscale" ] || { echo unknown; return; }
  "$tailscale" status 2>/dev/null | awk -v host="$1" '$2 == host { print ($0 ~ /offline/) ? "offline" : "online"; found = 1 }
                                                       END { if (!found) print "unknown" }'
}

status() {
  local name host state answer
  for name in windows ubuntu; do
    if [ "$name" = windows ]; then host=$WIN_HOST; else host=$UBUNTU_HOST; fi
    state=$(tailscale_state "$host")
    if [ "$state" = offline ]; then
      echo "$name ($host): off or asleep. Ask the founder to turn on the $name machine, and carry on with other work."
      continue
    fi
    if [ "$name" = windows ]; then
      answer=$("${WIN_SSH[@]}" hostname 2>/dev/null | tr -d '\r')
    else
      answer=$("${UBUNTU_SSH[@]}" hostname 2>/dev/null)
    fi
    if [ -n "$answer" ]; then
      echo "$name ($host): on, SSH answers."
    else
      echo "$name ($host): Tailscale says $state but SSH does not answer. If it was just turned on, it may still be" \
           "booting: try again in a minute, then ask the founder to check it is on and signed in."
    fi
  done
}

win_stdin() {
  local encoded
  # Progress records would otherwise reach stderr as CLIXML.
  encoded=$({ printf '%s\n' "\$ProgressPreference = 'SilentlyContinue'"; cat; } | iconv -f UTF-8 -t UTF-16LE | base64 | tr -d '\n') || return 1
  "${WIN_SSH[@]}" "powershell -NoProfile -EncodedCommand $encoded" 2>&1 | quiet
}

win() {
  local script=${1:?usage: side.sh win <script.ps1>}
  [ -f "$script" ] || { echo "no such script: $script" >&2; exit 2; }
  win_stdin < "$script"
}

ubuntu() {
  local remote=${1:?usage: side.sh ubuntu '<command>'}
  "${UBUNTU_SSH[@]}" "source ~/.cache/hba-sysroot/env.sh && $remote" 2>&1 | quiet
}

codex_status() {
  local failed=0
  echo "Windows ($WIN_HOST)"
  win_stdin <<'PS' || failed=1
$app = Get-AppxPackage -Name OpenAI.Codex | Select-Object -First 1
if (!$app) { Write-Output 'Codex app not found'; exit 1 }
$cli = Join-Path $app.InstallLocation 'app\resources\codex.exe'
if (!(Test-Path -LiteralPath $cli)) { Write-Output 'Codex CLI not found'; exit 1 }
& $cli --version
if ($LASTEXITCODE -ne 0) { exit 1 }
& $cli login status *> $null
if ($LASTEXITCODE -ne 0) { Write-Output 'Codex login check failed'; exit 1 }
Write-Output 'Signed in'
PS
  echo "Ubuntu ($UBUNTU_HOST)"
  ubuntu '
    ~/.local/bin/codex --version &&
    if ~/.local/bin/codex login status >/dev/null 2>&1; then
      echo "Signed in"
    else
      echo "Codex login check failed"; exit 1
    fi' || failed=1
  return "$failed"
}

case "${1:-}" in
  status) status ;;
  codex-status) codex_status ;;
  win) shift; win "$@" ;;
  ubuntu) shift; ubuntu "$@" ;;
  *) sed -n '2,7p' "$0" | sed 's/^# \{0,1\}//'; exit 2 ;;
esac
