# Codex on the HBA test machines

Keep the Mac thread in charge of the test matrix. Use [the normal SSH commands](../SKILL.md) for builds,
reruns and log collection. An independent Codex turn uses additional model capacity. Start or message a
session only when Sean has authorized delegation. Give it one question, its host, worktree, expected revision,
failing command, log path and allowed changes. Keep fixes with one owner.

## Choosing a thread

- For an existing desktop thread, use `list_threads` and verify its host, working directory and task with
  `read_thread`. Address `send_message_to_thread` by host and thread ID when authorized. Follow the reply
  with `wait_threads` or `read_thread`. Don't assume the latest HBA thread is yours.
- For a requested new sidebar thread, check `list_projects` for the target host **and** HBA checkout before
  using `create_thread`. The Mac's HBA project runs on the Mac. A connected host may have no HBA project listed.
- For a requested remote CLI session, run `codex exec` on the target through SSH. Keep its ID and output here.
  Both machines' CLI threads were reachable by ID from the Mac even when absent from Recents and remote
  history. A title alone didn't add them to those lists. If the user needs a sidebar thread, check the
  destination project first and report a missing project.

## CLI from the Mac

Run from the repo root. The second check prints CLI versions and sign-in results without sending a prompt.
If it fails, SSH testing can still proceed on any reachable host.

```bash
side=.claude/skills/hba-side-machines/scripts/side.sh
bash "$side" status
bash "$side" codex-status
```

Use an isolated worktree prepared as in [Getting a branch there](../SKILL.md#getting-a-branch-there).
Replace `<name>`, `<sha>` (full test HEAD on that host), `<command>` and `<log>`. These examples let the
agent read the failure. Run builds separately over SSH. If the sandbox blocks a read, collect the relevant
output over SSH and provide a redacted excerpt. Keep the SSH session attached until the turn exits.

### Ubuntu

The SSH shell needs the explicit CLI path. The helper loads the HBA sysroot. Feed the prompt on stdin
to keep it out of the remote shell command.

```bash
bash "$side" ubuntu '
  cd ~/src/worktrees/github.com/human-being-audio/human-being-audio/<name> &&
  test "$(git rev-parse HEAD)" = "<sha>" &&
  ~/.local/bin/codex exec --sandbox read-only --json -
' <<'PROMPT'
Diagnose the Ubuntu failure from <command> in <log>. Do not edit, build or delegate.
Report hostname, HEAD, the first failing test or compiler error, supporting lines and a suggested fix.
PROMPT
```

### Windows

Save the following in a local scratch file and run `bash "$side" win <file.ps1>` on the Mac.
Resolve the installed app each time because the package directory changes on update.

```powershell
$ErrorActionPreference = 'Stop'
$app = Get-AppxPackage -Name OpenAI.Codex | Select-Object -First 1
$cli = Join-Path $app.InstallLocation 'app\resources\codex.exe'
Set-Location -LiteralPath 'C:\w\<name>'
if ((git rev-parse HEAD) -ne '<sha>') { Write-Output 'Unexpected HEAD'; exit 1 }
$prompt = 'Diagnose the Windows failure from <command> in <log>. Do not edit, build or delegate. Report hostname, HEAD, first error, supporting lines and a suggested fix.'
& $cli exec --sandbox read-only --json $prompt
exit $LASTEXITCODE
```

## Following up

Capture each host's output separately. The helper combines diagnostics and JSON events, so read the
`thread_id` from the `thread.started` event and record it with the host, worktree and SHA.

1. In the Mac app, call `read_thread` with that `threadId` alone. Verify the returned `hostId`, `cwd` and
   initial prompt. Use that host and thread ID for the authorized follow-up. Match the returned `turnId`
   to the completed turn in `read_thread` and check its answer.
2. To test communication, ask each thread to remember a different marker, then ask it to return the
   original marker with a new number. Check shell execution separately with `hostname` and
   `git rev-parse --short HEAD`. Windows can answer messages even when the SSH-launched CLI fails to
   start PowerShell. Retrying the command in the same thread through the connected app worked without
   elevation. Direct SSH remains available for the build.
3. Verify the diagnosis against the log and rerun the affected check over SSH. A successful agent turn
   alone doesn't establish whether the command ran or the tests passed.

To follow up through the CLI instead, use the same host, account and worktree. Replace the invocation
in the corresponding example and supply the follow-up prompt. Use the recorded UUID, never `--last` on a
shared machine.

```bash
~/.local/bin/codex exec --sandbox read-only --json resume "<thread-id>" -
```

```powershell
& $cli exec --sandbox read-only --json resume '<thread-id>' $prompt
```
