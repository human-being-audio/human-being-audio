---
name: hba-side-machines
description: Test Human Being Audio on sean-ubuntu and desktop-530k0jr (desktop530) over SSH from the Mac Studio. Use for Windows or Linux builds, UI tests, RealtimeSanitizer, reproducing CI failures, checking connectivity or coordinating remote Codex or Claude sessions.
---

# The side machines

A failure found on a side machine costs minutes. The same failure found by the merge queue ejects the PR and costs an
hour of everyone's wall time, and pull requests never build on macOS or (mostly) Windows before the queue. So when a
change touches a platform's code or shared code, build it on Windows and Ubuntu while its PR checks run.

They are only for testing ahead of CI, driven over SSH. Don't propose them, or the Mac, as self-hosted GitHub runners:
the founder has ruled that out.

## Coordinating from the Mac Studio

Run ordinary builds and tests directly over SSH. Start independent checks together on the Mac, Windows and Ubuntu,
keeping a separate log for each. Start a build or a test run with `side.sh win-build` or `side.sh ubuntu-build`: each
machine then runs one at a time, and yours waits for the one ahead of it. Use `win` and `ubuntu` for short commands,
which don't wait. A build started any other way is not in the queue: look for one with
`Get-Process cmake,ninja,ctest -ErrorAction SilentlyContinue` on Windows and `pgrep -x 'cmake|ninja|ctest'` on Ubuntu.
Leave other sessions' worktrees and jobs alone.

For a requested Codex investigation, follow [remote Codex sessions](references/codex.md). To check both CLIs and
their sign-in status without starting a thread, run `bash .claude/skills/hba-side-machines/scripts/side.sh codex-status`.
If a CLI is unavailable, continue testing over SSH.

## Is it on?

```bash
bash .claude/skills/hba-side-machines/scripts/side.sh status
```

It reads `tailscale status` and then tries SSH. The machines are often simply off or asleep. When Tailscale says a
machine is offline, ask the founder in one line to turn it on and get on with other work. Don't debug keys, DNS or
firewalls for a machine that is off. Just after it is turned on, SSH can lag Tailscale by a minute.

The `sean-pc` SSH alias (Tailscale `sean9`, port 2244) is a different PC that is usually offline. It is not one of
these two.

## The two machines

| | Windows | Ubuntu |
|---|---|---|
| Tailscale name | `desktop-530k0jr` | `sean-ubuntu` |
| SSH | `ssh -F /dev/null -i ~/.ssh/sean_devices -o IdentitiesOnly=yes Sean@desktop-530k0jr` | `ssh sean-ubuntu` (user `sean`, key `~/.ssh/sean_ubuntu`) |
| Size | 8 cores, Windows 11 Pro | 16 cores, 30 GB, Ubuntu 26.04 (CI's) |
| Shell | `cmd`; PowerShell through `side.sh win` | `bash` |
| Clone | `C:\src\github.com\human-being-audio\human-being-audio` | `~/src/github.com/human-being-audio/human-being-audio` |
| Your worktrees | `C:\w\<name>`, logs `C:\w\<name>.log` | `~/src/worktrees/github.com/human-being-audio/human-being-audio/<name>` |
| Toolchain | Visual Studio 2022 Build Tools, LLVM in `C:\Program Files\LLVM`, Python 3.13 | no sudo: `source ~/.cache/hba-sysroot/env.sh` |

The Windows SSH needs `-F /dev/null`. Otherwise `~/.ssh/config` offers other keys first and Windows' OpenSSH gives up
before it reaches the right one. The SSH account is an administrator, so software installs work. The founder lets you
install any prerequisite on either machine.

The keys live on the studio Mac. From another machine, check that `~/.ssh/sean_devices` and `~/.ssh/sean_ubuntu`
exist before relying on SSH. If needed, use an authorized session already connected to the target machine.

## Getting a branch there

Choose one revision on the Mac with `git rev-parse HEAD`. Uncommitted edits stay on that machine. Use a fresh
detached worktree per run and verify `git rev-parse HEAD` there before building. The three default checkouts can
be on different commits. For a pushed branch, fetch it and use the full SHA in place of `<sha>` below.

```bash
# Ubuntu (on Windows the same git commands run in PowerShell, under C:\w)
cd ~/src/github.com/human-being-audio/human-being-audio && git fetch -q origin main <branch>
git worktree add --detach ~/src/worktrees/github.com/human-being-audio/human-being-audio/<name> <sha>
git -C <worktree> rev-parse HEAD
```

For a queue rehearsal, merge the same pinned main commit into the test worktrees with
`git -C <worktree> -c user.name=q -c user.email=q@l merge -q --no-edit <main-sha>`. Record both input SHAs
and compare `git -C <worktree> rev-parse 'HEAD^{tree}'` across machines. Independent merge commits can have
different IDs even when the files match.

For commits you haven't pushed, `git bundle create <file> origin/main..<branch>`, copy it over with `scp` (for
Windows, the same `-F /dev/null -i ~/.ssh/sean_devices -o IdentitiesOnly=yes` options, to `Sean@desktop-530k0jr:C:/w/`),
then `git fetch <file> <branch>:refs/heads/<name>` there.

To tell a PR's failure from one main already has, build the same product in a worktree of `origin/main` too.

## Windows

Write the PowerShell to a file and run it with `bash .claude/skills/hba-side-machines/scripts/side.sh win <file.ps1>`,
or `win-build` in place of `win` when it builds or tests.
The script sends it as `-EncodedCommand`, which avoids quoting through `cmd`, and filters SSH's warnings.

A product's build and tests exactly as CI runs them, about 4 to 7 minutes each:

```powershell
$env:CI = 'true'
Set-Location -LiteralPath 'C:\w\<name>' -ErrorAction Stop
pwsh -NoProfile -File cmake\windows-release.ps1 -Product <product> -Preset ci *> C:\w\<name>-<product>.log
exit $LASTEXITCODE
```

`cmake/windows-release.ps1` installs the pinned LLVM and ccache itself and runs configure, build and `ctest`.

- **`CI=true`**: timing tests read it. Strike Body's anatomy render allows 600 ms on CI and 150 ms otherwise, and
  these machines take 170 to 210 ms, so without it they report false failures.
- **ctest is not on an SSH session's PATH.** To rerun one test, use Visual Studio's copy:

  ```powershell
  $vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
  & "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe" --test-dir C:\w\<name>\products\<product>\build\ci -R <test> --output-on-failure
  ```
- **`python3`** is a copy of `python.exe` in `C:\Program Files\Python313`. The installer doesn't make one, and tests
  call `python3`. Without it, Windows' Store alias answers and the test fails.
- Run `git config core.longpaths true` in a new clone.
- **Afterbar needs vcpkg named.** Its `CMakeLists.txt` reads `VCPKG_INSTALLATION_ROOT`, which CI's runners set and an
  SSH session does not. Before `windows-release.ps1`:
  `$env:VCPKG_INSTALLATION_ROOT = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\vcpkg'`.
  Without it, configure fails with "Could not find toolchain file: /scripts/buildsystems/vcpkg.cmake".
- **Long runs**: put the loop in one script that writes a `PASS`/`FAIL` line per product to `C:\w\<run>.log`. Start it
  from a background Bash task, and keep that SSH session attached: what it started can end with it. Read the log with
  a second, short SSH. To stop a run, `Stop-Process` the processes whose command line names your script or
  `windows-release`.
- **PowerShell traps**: a pipeline that returns one item gives a scalar, and `$x[0]` of a string is its first
  character, so wrap results in `@(...)`.

## Ubuntu

The account has no sudo, so the machine's session unpacked the CI packages into a user-space root.
`source ~/.cache/hba-sysroot/env.sh` puts clang 22, clang-tidy 22, CMake, Ninja, ccache and Openbox on PATH and sets
`CC`, `CXX`, `CCACHE_DIR` and `CPM_SOURCE_CACHE`. `side.sh ubuntu '<command>'` sources it for you. There is no
clang-format: format on the Mac.

The same steps as CI's Ubuntu job, run from `products/<product>` in your worktree:

```bash
bash .claude/skills/hba-side-machines/scripts/side.sh ubuntu-build 'cd <worktree>/products/<product> &&
  cmake --preset ci && cmake --build --preset ci &&
  CI=true xvfb-run -a ../../cmake/with-window-manager.sh ctest --preset ci'
```

RealtimeSanitizer, which can't run on the Mac: `cmake --workflow --preset rtsan` in the same folder.

Afterbar finds libsecret through pkg-config, whose paths start at `/usr`, not at the user-space root. For Afterbar
alone, `export PKG_CONFIG_SYSROOT_DIR=~/.cache/hba-sysroot/root` before `cmake --preset ci`. Without it, configure fails
with "Imported target PkgConfig::SECRET includes non-existent path". Don't put it in `env.sh`: it would also move the
paths of packages the machine really has.

A package the sysroot lacks (CI's list is `cmake/ubuntu-26.04-packages.txt`) goes in the same way, without root:

```bash
cd ~/.cache/hba-sysroot/debs && apt-get download <package> && dpkg -x <package>_*.deb ../root
```

## Reporting

Report each host's revision, product, preset, test counts, failures or skipped checks, and log location.
Keep side-machine results separate from CI. A scripted editor test doesn't establish DAW or hardware playability.

## Their own Claude sessions

In Claude, when delegation is authorized and Claude Remote Control is running, find the current session with
`ListAgents` and use `SendMessage` for the requested work. These tools belong to Claude.

A session takes messages only when its `~/.claude/settings.json` has `"crossSessionInbound": "accept"` and the
founder has approved it once on claude.ai/code. If one doesn't answer, check the machine is on first. Their questions
about the queue or CI come to the merge-queue coordinator, not the founder.
