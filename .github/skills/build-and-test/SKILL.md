---
name: build-and-test
description: >-
  Build the X3 firmware and run the repository's host-side C++ tests and Python
  digest tests, then report what was and wasn't validated. Use after any change
  to src/, tools/, tests/, platformio.ini or weather_code_descriptions.json, or
  when asked to "build", "run tests", "verify", or "check it compiles".
---

# Build and test

Run from the repository root in PowerShell. Tools: PlatformIO Core (`pio`),
a host `g++` (MinGW-w64) and Python 3. The first build needs internet access
to install the pioarduino platform.

Shortcut: `pwsh -NoProfile -File tools/x3.ps1 check` runs steps 1-3 (`build`
or `test` for one part; it finds PlatformIO's `penv` when `pio` isn't on
`PATH`). The steps below are what it runs, for single-file use.

## 1. Firmware build

```powershell
pio run -e x3
```

It must end with `[SUCCESS]`. Report the `RAM:` and `Flash:` lines when a change
adds data or code. The app slot is 2 MB (`partitions.csv`), so watch Flash
usage. The pre-scripts regenerate `src/weather_codes_generated.h` and `src/wake_schedule_generated.h`.

## 2. Host C++ tests (`tests/*_test.cpp`)

Each test is a standalone `main()` with `assert`s that includes `../src/*.h`
directly. No Arduino, no framework.

```powershell
python tools\weather_codes.py
if ($LASTEXITCODE -ne 0) { throw "Weather catalog generation failed" }
python tools\wake_schedule.py
if ($LASTEXITCODE -ne 0) { throw "Wake schedule generation failed" }
New-Item -ItemType Directory -Force .cache\host-tests | Out-Null
Get-ChildItem tests\*_test.cpp | ForEach-Object {
  $exe = Join-Path .cache\host-tests ($_.BaseName + '.exe')
  & g++ -std=c++17 -Wall -Wextra $_.FullName -o $exe
  if ($LASTEXITCODE -ne 0) { throw "Compile failed: $($_.Name)" }
  & $exe
  if ($LASTEXITCODE -ne 0) { throw "Test failed: $($_.Name)" }
  Write-Host "PASS $($_.Name)"
}
```

For one area, compile just that file the same way. Treat new `-Wall -Wextra`
warnings as failures.

## 3. Python tests

```powershell
Get-ChildItem tests\*_test.py | ForEach-Object {
  python $_.FullName
  if ($LASTEXITCODE -ne 0) { throw "Failed: $($_.Name)" }
}
```

These cover the `tools/*_digest.py` scripts, with the network mocked, and
`tools/wake_schedule.py` (validation, global overrides and the wakes-per-day
estimate).

## Writing tests

Follow the **Testing policy** in `AGENTS.md`: always run the existing tests,
but add new tests only for major features or core functionality (a new data
contract, retained-data layout, schedule, wake or navigation rules). Don't add
them for small features, tweaks, drawing, refactors or routine fixes.

When a test is warranted:

- Put new logic in a host-testable header (`src/<area>.h`, no Arduino types)
  so it can be tested here; keep the `.cpp` files as wiring.
- Add cases to the existing `tests/<area>_test.cpp`. Create a new file only for
  a new header. Test boundaries, malformed or older JSON, and corrupted
  retained bytes (`valid()` returning false).
- `*_view.cpp` drawing needs Adafruit GFX and isn't host-tested.

## Reporting

Always state which of these ran and passed, and what wasn't validated:
panel rendering (for drawing changes, `tools/x3.ps1 capture <view>` and the
`capture-screens` skill show it in the emulator), live network sources, and
anything in the `hardware-safety` skill's physical-check list.
