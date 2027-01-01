---
name: debug-x3
description: >-
  Diagnose Xteink X3 firmware problems: read serial logs, decode ESP32-C3
  crashes and backtraces, investigate boot loops, watchdog resets, heap or
  stack exhaustion, Wi-Fi/HTTPS/digest failures, wrong wake or sleep timing,
  blank or stale screens, and button issues, and run the firmware in the
  eink-qemu emulator. Use for "it crashed", "reboots", "screen doesn't update",
  "stuck on Starting", "no data", or "debug" requests.
---

# Debug the X3 firmware

Any step that uses the physical device (monitor, reset, flash) is gated by
the `hardware-safety` skill. Prefer evidence the user already has (pasted
logs) before asking for a device session.

## Serial log

USB CDC at 115200 baud (`pio device monitor --port <COMx> --baud 115200`).
Useful lines, each prefixed by area:

- Boot: `X3 landscape dashboard boot; reset reason R, wake cause C.`
  Wake cause 0 = cold boot, 4 = timer, 7 = Power/GPIO. Reset reasons follow
  `esp_reset_reason_t` (1 power-on, 3 software, 4 panic, 5–7 watchdogs,
  8 deep-sleep wake, 9 brown-out).
- `Display probe:` / `Display driver:`: controller detection and free heap.
  `Diagnostic halted:` loops forever on purpose (inconclusive probe or no
  framebuffer); no waveform is sent.
- `Wake:` shows which retained snapshots were restored. `Refresh:` shows the
  wake plan (none, scheduled, all dashboards).
- `Refresh status S; failures F; ... next attempt in N s.`: `S` is
  `Schedule::Status` (0 Ok, 1 NoNetwork, 2 NoData, 3 WorkerUnavailable).
- `Refresh complete: free heap, minimum heap, worker stack free`: watch
  these after adding fetches or large locals (worker stack is 12 KB).
- `Sport:` / `Surf:` / `Trends: digest unavailable` means the previous digest
  was kept. `Display error:` covers panel retries. `Navigation:` logs each
  accepted button. `Sleeping for N seconds` is printed just before deep sleep.

## Crashes

- Decode `Backtrace:`/`MEPC` addresses against `.pio\build\x3\firmware.elf`
  built from the **same commit**: the VS Code `esp-decoder` extension,
  `monitor_filters = esp32_exception_decoder`, or
  `riscv32-esp-elf-addr2line -pfiaC -e .pio\build\x3\firmware.elf <addr...>`.
- Typical causes here: worker stack overflow (big `String`s or buffers in
  `refreshDashboard`), heap exhaustion on HTTPS (`HTTP_BODY_LIMIT` is 24 KB),
  drawing while not holding `dashboardMutex`, out-of-range enums from corrupt
  RTC data (every restore must pass `valid()`).

## Behavior problems (check the code first)

- **Wrong refresh time:** `Schedule::nextWake`/`feedDue`, global and quiet periods,
  configured profile time zone, and whether the clock was set (from the HTTP `Date`
  header). Reproduce in `tests/schedule_test.cpp` with the same epoch/offset.
- **Data not updating after Power:** expected with `refresh_on_power: false` in `wake_schedule.json`
  (default) when a usable cache exists (`WakePlan::plan`).
- **Lost state after sleep:** a size change of a retained struct changes its
  magic (expected once after flashing). Otherwise check `RetainedValue::NoInit`
  use and `valid()`.
- **Digest shows an error:** fetch `https://guyker.github.io/xteink-x3-dashboard/<name>.json`
  and run its parser in the host test; check the workflow run log.
- **Buttons:** ADC thresholds in `Navigation::decodePrimary/Secondary` need a
  device check. The 35 ms debounce ignores presses held from wake.

## Emulator (eink-qemu)

`tools/x3.ps1 emulate` opens the window; `tools/x3.ps1 capture <view>` runs
headless and keeps the firmware log in `.cache/emu/serial.log` (see
`capture-screens`). `EINK_QEMU` points at the user's eink-qemu checkout; the
manual command is in README "Run in the X3 emulator". It disables the timer
watchdog, emulates the BQ27220 (`-Battery 15`, or `-global
bq27220.current-ma=300` by hand), uses the open `PICSimLabWifi` network, and
`P` presses Power. Under `-icount` a busy guest runs slower than real time,
so short key presses can fall under the 35 ms debounce. After an emulated
deep sleep `time()` has been observed far in the future. It doesn't validate
the real panel, timing, power or battery. Say so.
