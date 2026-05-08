# Deskflow Windows Mouse Multiplier Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Patch Deskflow's Windows secondary mouse injection so it scales relative `dx/dy` by an env-driven multiplier, build a v1.26.0-compatible Windows x64 portable via GitHub Actions, and deploy as a drop-in replacement on lanPC (192.168.10.20).

**Architecture:** Single-file source change in `src/lib/platform/MSWindowsDesks.cpp::deskMouseRelativeMove`. Multiplier read once per process from env var `DESKFLOW_MOUSE_RELATIVE_FACTOR` (default 1.0, clamped to (0, 10]). Build executes on user's GitHub fork (`lanbipu1988/deskflow`) using the upstream `continuous-integration.yml` workflow's `windows-2022-x64` matrix entry — no local Windows toolchain needed. Deploy by extracting the portable 7z over `D:\Program Files\Deskflow\` on lanPC, set the env var at machine scope, restart the `Deskflow` service.

**Tech Stack:** C++20, CMake 3.24+, Qt 6.10.2, MSVC 2022 (CI-side), GitHub Actions, PowerShell over SSH for remote ops, 7-Zip for archive extraction.

**Pre-conditions known true:**
- Working tree at `/Users/bip.lan/AIWorkspace/IT-specialist/deskflow` is clean, `origin = deskflow/deskflow`, tag `v1.26.0` present.
- lanPC (192.168.10.20) currently runs Deskflow 1.26.0 stable in `D:\Program Files\Deskflow\`, service named `Deskflow` running, accessible via `ssh lanpc@192.168.10.20`.
- mac side already has "使用相对鼠标移动" (relativeMouseMoves=true) enabled in Deskflow server config.
- Logitech Options+ has been ruled out as the cause; remaining gap is Deskflow's hard-coded 1:1 scaling on Windows.

---

## File Structure

**Modified files:**
- `src/lib/platform/MSWindowsDesks.cpp` — add multiplier logic in `deskMouseRelativeMove` (lines 427–458).

**No new files**. No protocol/header/cmake changes — this is a one-function-body patch so the binary stays binary-compatible with the v1.26.0 server peer (mac-side Deskflow stays untouched).

**Why a single function:** the patch is ABI-neutral, doesn't add new config schema, and never affects code paths outside Windows secondary relative mode. Fewest moving parts that solve the problem.

---

## Task 1: Fork & branch setup (mac local)

**Files:**
- Modify: working tree at `/Users/bip.lan/AIWorkspace/IT-specialist/deskflow`

- [ ] **Step 1.1: Verify gh CLI authentication**

```bash
cd /Users/bip.lan/AIWorkspace/IT-specialist/deskflow
gh auth status
```

Expected: `Logged in to github.com as lanbipu1988` (or similar). If not, run `gh auth login` and follow prompts.

- [ ] **Step 1.2: Create fork (idempotent)**

```bash
gh repo fork deskflow/deskflow --clone=false --remote=false
```

Expected: either `Created fork lanbipu1988/deskflow` or `lanbipu1988/deskflow already exists`. Both are fine.

- [ ] **Step 1.3: Enable GitHub Actions on the fork**

```bash
gh api -X PUT /repos/lanbipu1988/deskflow/actions/permissions \
  -f enabled=true -f allowed_actions=all
```

Expected: HTTP 204, no output. (Forked repos have Actions disabled by default.)

- [ ] **Step 1.4: Add fork as a second remote**

```bash
git remote get-url fork 2>/dev/null || \
  git remote add fork git@github.com:lanbipu1988/deskflow.git
git remote -v
```

Expected: shows `origin` (deskflow/deskflow) AND `fork` (lanbipu1988/deskflow).

- [ ] **Step 1.5: Fetch fork & create working branch from v1.26.0 tag**

```bash
git fetch fork
git checkout -B mouse-multiplier-v1.26.0 v1.26.0
git status
```

Expected: clean working tree, `On branch mouse-multiplier-v1.26.0`, branch HEAD = tag v1.26.0 commit.

---

## Task 2: Source code modification

**Files:**
- Modify: `src/lib/platform/MSWindowsDesks.cpp:427-458` (the `deskMouseRelativeMove` function body).

- [ ] **Step 2.1: Read current function to confirm site**

```bash
sed -n '425,462p' src/lib/platform/MSWindowsDesks.cpp
```

Expected: shows the function exactly as documented in the brainstorm — `int oldSpeed[4];`, `SystemParametersInfo(SPI_GETMOUSE...)`, `send_mouse_input(MOUSEEVENTF_MOVE, dx, dy, 0);`, `SystemParametersInfo(SPI_SETMOUSE...)`. If the function diverges from this snapshot, STOP and re-plan — line numbers/refactors may have happened between the read and now.

- [ ] **Step 2.2: Apply the edit**

Replace the body of `void MSWindowsDesks::deskMouseRelativeMove(int32_t dx, int32_t dy) const` with the version below. The change introduces a static-init lambda that reads `DESKFLOW_MOUSE_RELATIVE_FACTOR` once per process, clamps it to (0, 10], and scales `dx/dy` before passing them to `send_mouse_input`. Original acceleration save/restore behavior is preserved.

```cpp
void MSWindowsDesks::deskMouseRelativeMove(int32_t dx, int32_t dy) const
{
  // relative moves are subject to cursor acceleration which we don't
  // want.so we disable acceleration, do the relative move, then
  // restore acceleration.  there's a slight chance we'll end up in
  // the wrong place if the user moves the cursor using this system's
  // mouse while simultaneously moving the mouse on the server
  // system.  that defeats the purpose of deskflow so we'll assume
  // that won't happen.  even if it does, the next mouse move will
  // correct the position.

  // Custom: scale dx/dy by env var DESKFLOW_MOUSE_RELATIVE_FACTOR
  // (default 1.0, clamped to (0, 10]). Read once per process.
  static const double s_factor = []() {
    char buf[32] = {0};
    size_t len = 0;
    if (getenv_s(&len, buf, sizeof(buf), "DESKFLOW_MOUSE_RELATIVE_FACTOR") == 0 && len > 1) {
      const double v = std::atof(buf);
      if (v > 0.0 && v <= 10.0) {
        return v;
      }
    }
    return 1.0;
  }();
  const int32_t scaled_dx = static_cast<int32_t>(dx * s_factor);
  const int32_t scaled_dy = static_cast<int32_t>(dy * s_factor);

  // save mouse speed & acceleration
  int oldSpeed[4];
  bool accelChanged =
      SystemParametersInfo(SPI_GETMOUSE, 0, oldSpeed, 0) && SystemParametersInfo(SPI_GETMOUSESPEED, 0, oldSpeed + 3, 0);

  // use 1:1 motion
  if (accelChanged) {
    int newSpeed[4] = {0, 0, 0, 1};
    accelChanged = SystemParametersInfo(SPI_SETMOUSE, 0, newSpeed, 0) ||
                   SystemParametersInfo(SPI_SETMOUSESPEED, 0, newSpeed + 3, 0);
  }

  // move relative to mouse position
  send_mouse_input(MOUSEEVENTF_MOVE, scaled_dx, scaled_dy, 0);

  // restore mouse speed & acceleration
  if (accelChanged) {
    SystemParametersInfo(SPI_SETMOUSE, 0, oldSpeed, 0);
    SystemParametersInfo(SPI_SETMOUSESPEED, 0, oldSpeed + 3, 0);
  }
}
```

`<cstdlib>` (which provides `std::atof` and `getenv_s`) is already transitively included via existing headers in this TU; no `#include` change required. If CI lint/build complains about either symbol, add `#include <cstdlib>` near the top of `MSWindowsDesks.cpp`.

- [ ] **Step 2.3: Diff sanity check**

```bash
git diff src/lib/platform/MSWindowsDesks.cpp
```

Expected: a single hunk in `deskMouseRelativeMove` that adds the `static const double s_factor = ...` lambda, two `scaled_dx/dy` locals, and changes the `send_mouse_input` argument from `dx, dy` to `scaled_dx, scaled_dy`. No other functions touched.

- [ ] **Step 2.4: clang-format the file (CI lint requires v20.1.0)**

```bash
clang-format --version    # must report 20.1.0
clang-format -i src/lib/platform/MSWindowsDesks.cpp
git diff src/lib/platform/MSWindowsDesks.cpp
```

Expected: no further whitespace/format changes (or only trivial ones); lint will be green. If `clang-format` is missing or wrong version: `pipx install --global clang-format==20.1.0`.

- [ ] **Step 2.5: Commit**

```bash
git add src/lib/platform/MSWindowsDesks.cpp
git commit -m "feat(win): apply env-driven multiplier to relative mouse delta

Adds DESKFLOW_MOUSE_RELATIVE_FACTOR (default 1.0, clamp 0<v<=10) to
scale dx/dy in deskMouseRelativeMove on Windows secondary, compensating
for the rate mismatch between macOS server-side cursor acceleration
and Deskflow's hard-coded 1:1 relative injection on Windows.

Set the env var at machine scope before service start."
```

Expected: clean commit, branch advances by 1 commit.

---

## Task 3: Push to fork & trigger CI

- [ ] **Step 3.1: Force-push branch to fork's master to trigger workflow**

The CI workflow only triggers on `push` to `master` or pull_request. Easiest path: overwrite `fork/master` (which is your own copy, not upstream).

```bash
git push fork mouse-multiplier-v1.26.0:master --force
```

Expected: push completes; remote `lanbipu1988/deskflow` master now points at our commit.

- [ ] **Step 3.2: Confirm a workflow run kicked off**

```bash
sleep 10
gh run list --repo lanbipu1988/deskflow --workflow=continuous-integration.yml --limit 3
```

Expected: top row is `queued` or `in_progress`, branch=master, with our commit message.

- [ ] **Step 3.3: Capture run ID for monitoring**

```bash
RUN_ID=$(gh run list --repo lanbipu1988/deskflow --workflow=continuous-integration.yml --limit 1 --json databaseId --jq '.[0].databaseId')
echo "RUN_ID=$RUN_ID"
```

Expected: numeric ID, e.g. `12345678901`.

---

## Task 4: Wait for windows-2022-x64 build & download artifact

The full matrix runs ~20 jobs in parallel on free GitHub runners. We only care about `windows-2022-x64`; once that job's `Upload` step completes, the artifact is downloadable while other jobs may still be running.

- [ ] **Step 4.1: Poll only the windows-2022-x64 job**

```bash
while true; do
  STATUS=$(gh run view "$RUN_ID" --repo lanbipu1988/deskflow --json jobs \
    --jq '.jobs[] | select(.name=="windows-2022-x64") | (.conclusion // .status)')
  echo "$(date +%H:%M:%S) windows-2022-x64: $STATUS"
  case "$STATUS" in
    success)  echo "OK"; break ;;
    failure|cancelled|timed_out) echo "BUILD FAILED"; break ;;
  esac
  sleep 60
done
```

Expected: eventually `success`. Typical wall-clock: 20–30 min. If `BUILD FAILED`, dump logs:

```bash
gh run view "$RUN_ID" --repo lanbipu1988/deskflow --log --job=$(gh run view "$RUN_ID" --repo lanbipu1988/deskflow --json jobs --jq '.jobs[] | select(.name=="windows-2022-x64") | .databaseId') | tail -200
```

Read failure, fix code, re-commit, re-push (Task 2.5 + 3.1), restart polling.

- [ ] **Step 4.2: Download the windows-x64 package artifact**

```bash
mkdir -p /tmp/deskflow-multiplier-build
cd /tmp/deskflow-multiplier-build
gh run download "$RUN_ID" --repo lanbipu1988/deskflow \
  --name package-deskflow-windows-2022-x64 --dir .
ls -la
```

Expected: directory contains `deskflow-*.msi` and `deskflow-*-portable.7z` (and possibly other variants). We'll prefer the portable 7z for drop-in deployment.

- [ ] **Step 4.3: Identify the portable 7z path**

```bash
PORTABLE=$(ls deskflow-*win-x64-portable.7z 2>/dev/null | head -1)
echo "PORTABLE=$PORTABLE"
test -n "$PORTABLE" || { echo "No portable.7z found in artifact"; ls; exit 1; }
```

Expected: a path like `deskflow-1.26.0-win-x64-portable.7z`. If absent, fall back to MSI deploy (Task 6 alternate notes below).

---

## Task 5: Stop service & back up current install on lanPC

- [ ] **Step 5.1: Stop Deskflow service and kill any stragglers**

```bash
ssh lanpc@192.168.10.20 'powershell -Command "Stop-Service Deskflow -Force; Start-Sleep -Seconds 2; Get-Process deskflow* -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue; Get-Service Deskflow | Select Name, Status"'
```

Expected: `Status = Stopped`. No deskflow processes left.

- [ ] **Step 5.2: Backup current install dir (rename, not copy)**

```bash
ssh lanpc@192.168.10.20 'powershell -Command "$bak = ''D:\Program Files\Deskflow.bak.before-multiplier''; if (Test-Path $bak) { Remove-Item -Recurse -Force $bak }; Rename-Item -LiteralPath ''D:\Program Files\Deskflow'' -NewName ''Deskflow.bak.before-multiplier''; Test-Path $bak"'
```

Expected: `True`. Old `D:\Program Files\Deskflow\` renamed to `.bak.before-multiplier`.

- [ ] **Step 5.3: Recreate empty install dir for extraction target**

```bash
ssh lanpc@192.168.10.20 'powershell -Command "New-Item -ItemType Directory -Path ''D:\Program Files\Deskflow'' -Force | Out-Null"'
```

Expected: no error.

---

## Task 6: Deploy new portable binaries to lanPC

- [ ] **Step 6.1: Ensure 7-Zip is installed on lanPC**

```bash
ssh lanpc@192.168.10.20 'powershell -Command "if (-not (Test-Path ''C:\Program Files\7-Zip\7z.exe'')) { winget install --id 7zip.7zip --silent --accept-package-agreements --accept-source-agreements }"'
```

Expected: silent install or no-op.

- [ ] **Step 6.2: Confirm 7z.exe present**

```bash
ssh lanpc@192.168.10.20 'powershell -Command "Test-Path ''C:\Program Files\7-Zip\7z.exe''"'
```

Expected: `True`.

- [ ] **Step 6.3: SCP the portable archive to lanPC**

```bash
cd /tmp/deskflow-multiplier-build
scp "$PORTABLE" lanpc@192.168.10.20:'C:/Temp/deskflow-multiplier.7z'
```

Expected: transfer completes.

- [ ] **Step 6.4: Extract over install dir**

```bash
ssh lanpc@192.168.10.20 'powershell -Command "& ''C:\Program Files\7-Zip\7z.exe'' x C:\Temp\deskflow-multiplier.7z -o''D:\Program Files\Deskflow'' -y" '
```

Expected: `Everything is Ok`. Files extracted into `D:\Program Files\Deskflow\`.

- [ ] **Step 6.5: Sanity check binary version + recent build timestamp**

```bash
ssh lanpc@192.168.10.20 'powershell -Command "@(''deskflow.exe'',''deskflow-core.exe'',''deskflow-daemon.exe'') | ForEach-Object { $p = ''D:\Program Files\Deskflow\'' + $_; if (Test-Path $p) { $i = Get-Item $p; $vi = $i.VersionInfo; ''{0} -> {1} ({2:yyyy-MM-dd HH:mm}) {3} bytes'' -f $_, $vi.ProductVersion, $i.LastWriteTime, $i.Length } else { $_ + '' MISSING'' } }"'
```

Expected: all three exes present, ProductVersion `1.26.0.0`, LastWriteTime within today's CI run window, Length differs from backup (because the binary has our patch).

**Alternate path (no portable 7z):** if Task 4.3 found no portable, scp the MSI to lanPC and `msiexec /i C:\Temp\deskflow-multiplier.msi /quiet /norestart` after first running `msiexec /x` against the existing product. Skip Task 5.2/5.3/6.1-6.4. Then jump to Task 7.

---

## Task 7: Set env var, restart service, verify mouse path

- [ ] **Step 7.1: Set system-wide env var (initial value 2.0)**

```bash
ssh lanpc@192.168.10.20 'powershell -Command "[System.Environment]::SetEnvironmentVariable(''DESKFLOW_MOUSE_RELATIVE_FACTOR'', ''2.0'', ''Machine'')"'
```

Expected: no output, no error.

- [ ] **Step 7.2: Verify the env var is actually set at Machine scope**

```bash
ssh lanpc@192.168.10.20 'powershell -Command "[System.Environment]::GetEnvironmentVariable(''DESKFLOW_MOUSE_RELATIVE_FACTOR'', ''Machine'')"'
```

Expected: `2.0`. (User-scope or process-scope readouts won't reflect this — Machine scope is what services inherit at start.)

- [ ] **Step 7.3: Start Deskflow service**

```bash
ssh lanpc@192.168.10.20 'powershell -Command "Start-Service Deskflow; Start-Sleep -Seconds 3; Get-Service Deskflow | Select Name, Status"'
```

Expected: `Status = Running`.

- [ ] **Step 7.4: Confirm processes spawn + log clean**

```bash
ssh lanpc@192.168.10.20 'powershell -Command "Get-Process deskflow* | Select Name, Id, Path; Get-Content ''C:\ProgramData\Deskflow\deskflow-daemon.log'' -Tail 15"'
```

Expected: `deskflow-daemon` running with Path = `D:\Program Files\Deskflow\deskflow-daemon.exe` (new install). Log shows recent `Deskflow Daemon v1.26.0` start, no crash, `connected to secure socket` on first mac mouse-over.

- [ ] **Step 7.5: Confirm core process inherits the env var (process-level visibility)**

```bash
ssh lanpc@192.168.10.20 'powershell -Command "$p = Get-Process deskflow-core -ErrorAction SilentlyContinue; if ($p) { (Get-Process -Id $p.Id).StartInfo.EnvironmentVariables[''DESKFLOW_MOUSE_RELATIVE_FACTOR''] } else { ''core not yet spawned, will inherit on first connect'' }"'
```

Expected: `2.0` (after first time mouse moves to PC) OR `core not yet spawned...`.

---

## Task 8: Verify mouse feel and tune multiplier

- [ ] **Step 8.1: Manual feel test by user**

User: with mac-side Deskflow already configured (relativeMouseMoves=true), move mouse from mac to PC and back. Compare cruising speed and short-flick response. Note whether PC speed feels balanced with mac.

- [ ] **Step 8.2: Tune in increments if needed**

If PC still feels slow → bump factor up (try 2.5, then 3.0).
If PC feels too fast/jittery → dial back (1.5, 1.25).

```bash
NEW_FACTOR=2.5    # or whatever
ssh lanpc@192.168.10.20 "powershell -Command \"[System.Environment]::SetEnvironmentVariable('DESKFLOW_MOUSE_RELATIVE_FACTOR', '$NEW_FACTOR', 'Machine'); Restart-Service Deskflow\""
```

Expected: env var updated, service restarts within 5 sec, new factor in effect on next mouse-over to PC. Repeat 8.1.

- [ ] **Step 8.3: Persist final value as auto-memory**

After settling on a value, record it for future sessions: factor=$X means "comfortable for {user} on lanPC + mac with macOS rate setting $Y". Save as a project memory if the value will likely need to be tweaked again later.

- [ ] **Step 8.4: (Optional) Cleanup `D:\Program Files\Deskflow.bak.before-multiplier`**

Once stable for a day or two:

```bash
ssh lanpc@192.168.10.20 'powershell -Command "Remove-Item -Recurse -Force ''D:\Program Files\Deskflow.bak.before-multiplier''"'
```

(Skip if you want to keep a rollback target indefinitely.)

---

## Rollback (if anything breaks)

```bash
ssh lanpc@192.168.10.20 'powershell -Command "Stop-Service Deskflow -Force; Remove-Item -Recurse -Force ''D:\Program Files\Deskflow''; Rename-Item -LiteralPath ''D:\Program Files\Deskflow.bak.before-multiplier'' -NewName ''Deskflow''; [System.Environment]::SetEnvironmentVariable(''DESKFLOW_MOUSE_RELATIVE_FACTOR'', $null, ''Machine''); Start-Service Deskflow; Get-Service Deskflow"'
```

This restores the pre-patch v1.26.0 stable, removes the env var, and starts the service. End state identical to "before this plan was executed".

---

## Self-review

- **Spec coverage:** Identify change site (Task 2.1) ✓ — Add configurable multiplier with sane default (Task 2.2, env var, default 1.0) ✓ — Build Windows x64 v1.26.0-compatible (Tasks 1.5 + 3, branch from v1.26.0 tag, drop-in same ProductVersion) ✓ — Deploy to lanPC (Tasks 5–7) ✓ — Verify mouse feel (Task 8) ✓.
- **No placeholders:** every code block contains real, executable content. Task 8.2 uses `NEW_FACTOR` as a named bash variable (not a TBD).
- **Type/name consistency:** `DESKFLOW_MOUSE_RELATIVE_FACTOR` used identically in C++ source, env-set commands, and verification reads. `s_factor` only referenced inside the function. Branch name `mouse-multiplier-v1.26.0` consistent across Tasks 1, 2, 3.
- **Risks called out:** (a) `clang-format` version mismatch fails CI — Task 2.4 enforces; (b) Actions disabled on fork — Task 1.3 enables; (c) portable 7z absent from artifact — alternate MSI path noted in Task 6; (d) env var scope wrong (User vs Machine) — Task 7.1 explicitly uses Machine; (e) full rollback documented separately.
