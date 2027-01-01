---
name: capture-screens
description: >-
  Run the X3 firmware in the eink-qemu emulator and save PNG screenshots of
  dashboards (Weather, Outside, Hourly, Sport, Surf, Trends), then inspect
  them. Use after drawing or layout changes, when adding a dashboard, before
  and after a refactor, or for "show me", "screenshot", "capture", "what does
  the screen look like" or "run the app" requests.
---

# Capture dashboard screenshots

`tools/emulator.py` (wrapped by `tools/x3.ps1`) boots the latest build in
eink-qemu, waits for the first deep sleep, presses Power, navigates with the
emulated buttons and saves one landscape PNG per view. It confirms every step
from the serial log (`Navigation: action ... -> <View>`, `Display: rendering
<View>`), so a saved image is the named view, fully drawn.

## Run

```powershell
pwsh -NoProfile -File tools/x3.ps1 capture <views> [-NoBuild] [-Offline] [-Battery 15] [-Out <dir>]
```

- Views: `weather` (default), `outside`, `hourly`, `sport`, `surf`, `trends`,
  `all`; aliases `main`, `24h`, `tennis`. Names follow the `VIEWS` table
  (`viewName()`) in `src/views.cpp`; a new dashboard works without changing
  the script once it is in that table and reachable with Confirm.
- Output: `.cache/screens/<view>.png` (git-ignored), 792×528.
- `-Offline`: no network, for error/stale screens. `-Battery 15` or `5`:
  low/critical warnings. `-NoBuild`: reuse `.pio/build/x3`.
- One run takes about 30 s to boot and fetch, plus a few seconds per view.
- `tools/x3.ps1 emulate` opens the interactive window instead (arrows =
  Next/Previous, Enter = Confirm, Backspace = Back, P = Power).

Then view each PNG and describe it: clipped or overlapping text, empty
areas, wrong icons, error or "OLD DATA" states, and differences from the
README's description of that dashboard.

## Before/after comparison

```powershell
pwsh -NoProfile -File tools/x3.ps1 compare -Baseline [views] -Offline   # before the change
pwsh -NoProfile -File tools/x3.ps1 compare [views] -Offline             # after it
```

- Views default to `all`. The baseline is `.cache/screens/baseline`, new
  captures go to `.cache/screens/current`, and every changed view gets
  `.cache/screens/diff/<view>.png` (before | after | changed pixels in red).
- Offline screens are identical on every run, so for a refactor any reported
  change is a real regression or intended change. View each diff image and
  explain it. Online comparisons also change with the clock and data.
- Offline runs take about 2 minutes per view: each Power wake waits out the
  30 s Wi-Fi timeout. Navigation is pressed right after the wake so the
  firmware draws before its idle timer ends. Capture the baseline and the new
  screens with the same view list, so each view sees the same wake sequence.
- `compare -Baseline <views>` replaces only those views' baseline screens.
- Forgot the baseline? Build the old commit in a worktree
  (`git worktree add --detach <dir> <commit>`, then `pio run -e x3` there) and
  run `python tools/emulator.py capture all --offline --out
  <repo>/.cache/screens/baseline` from it; remove the worktree afterwards.
- To compare two existing folders: `python tools/emulator.py diff <before> <after>`.

## Requirements and failures

- `EINK_QEMU` must point at an eink-qemu checkout with a native QEMU build
  (README "Run in the X3 emulator"); Pillow must be installed. If either is
  missing, say so and don't try to install or build eink-qemu unasked.
- On a timeout the script prints the last serial lines and keeps
  `.cache/emu/serial.log`; use the `debug-x3` skill to read it. QEMU's own
  error output is in `.cache/emu/qemu.err` and is shown when QEMU exits or
  can't be controlled.
- An offline run sometimes stops right after `Refresh: all dashboards` with
  QEMU using almost no CPU, or reports an ignored button. Both are emulator
  flakes seen with unchanged firmware: stop leftover `qemu-system-riscv32`
  processes from earlier runs (check their command line first), then rerun
  only the missing views.
- The emulator accepts only the stock `x3` image, which ignores local Wi-Fi
  and device profiles. If an old or device image is rejected, rebuild `x3`.

## Limits (report them)

- Data is live and fetched at capture time, so two captures differ when the
  data changes. For a refactor, use `compare` with `-Offline` (below).
- The clock is set from HTTP Date headers like on the device, but after the
  emulated deep sleep `time()` was observed far in the future (Trends showed
  "75260349 d ago"). Treat ages and countdowns in captures as unreliable;
  "OLD DATA" can be genuine (digests older than 2 h) or this artifact.
- The emulator does not validate the real panel, button ADC thresholds,
  timing, deep-sleep power or battery life (see `hardware-safety`).
