---
name: x3-toolchain
description: >-
  Reference for the Xteink X3 (ESP32-C3) development toolchain used by this
  repository: pioarduino PlatformIO platform, Arduino-ESP32 core and ESP-IDF
  APIs, RISC-V GCC, esptool, OpenOCD/GDB, Adafruit GFX, the vendored FreeInk
  display code, host g++ tests, Python digest tools, GitHub Actions/Pages and
  the eink-qemu emulator, plus vetted tools to consider later. Use when
  choosing an API or library, changing platformio.ini, upgrading the platform,
  setting up a machine or editor, or adding a new dev tool.
---

# X3 toolchain

The target is the **Xteink X3**: ESP32-C3 (single-core RISC-V, 160 MHz,
~320 KB RAM, 8 KB RTC memory), 16 MB DIO flash, native USB Serial/JTAG, a
792×528 monochrome e-ink panel (UC8253/UC8279 controller variants), buttons
read through two ADC pins plus Power on GPIO3, and a BQ27220 fuel gauge on I2C.

## In use now

| Tool | Version / pin | Where | Notes |
|---|---|---|---|
| PlatformIO Core + **pioarduino** platform | Core 6.2.0+, `espressif32` 61.04.00 (pinned URL) | `platformio.ini` | Use the pioarduino VS Code extension, not the official PlatformIO one (`.vscode/extensions.json`). Board profile `esp32-c3-devkitm-1`, overridden to 16 MB DIO. |
| Arduino-ESP32 core | 4.0.0 | via the platform | `WiFi`, `Wire`, `analogRead`, `ESP.*`. |
| ESP-IDF libraries | 6.1.1 (prebuilt with the core) | via the platform | Used directly: `esp_http_client` + `esp_crt_bundle` (HTTPS), `esp_sleep`, `driver/gpio` holds, `RTC_NOINIT_ATTR`/`RTC_DATA_ATTR`, FreeRTOS tasks/queues/mutexes. Use IDF 6.x APIs. Don't introduce `HTTPClient` or `ArduinoJson` without asking. |
| Compiler | `riscv32-esp-elf` GCC 15.2, `-std=gnu++2a` | `build_flags` | Host tests use `g++ -std=c++17`, so headers shared with tests must stay C++17-compatible. |
| Build flags | `ARDUINO_USB_MODE=1`, `ARDUINO_USB_CDC_ON_BOOT=1`, `FREEINK_DEVICE_X3=1`, `EINK_DISPLAY_SINGLE_BUFFER_MODE=1` | `platformio.ini` | `X3_*` options (`X3_REFRESH_ON_POWER`, `X3_ROTATE_CLOCKWISE`, `X3_SLEEP_SECONDS`, `X3_UPDATE_MINUTES`, `X3_SLOW_PERIODS`, `X3_RETRY_MINUTES`, `X3_WEEKEND_ICON_SET`, `X3_HOLD_POWER_LATCH`, digest URLs) are `#ifndef` defaults in `src/config.h`/`src/schedule.h`; override with `-D` or `PLATFORMIO_BUILD_FLAGS`. |
| Partitions | two 2 MB app slots | `partitions.csv` | The app must fit 2 MB; check the `Flash:` line. |
| Graphics | Adafruit GFX 2.0.1 (+ transitive BusIO 1.17.4) | `lib_deps` | 1-bit `GFXcanvas1` in landscape; GFX fonts (`FreeSans*`) plus generated fonts in `src/`. |
| Display / detection | FreeInk SDK `11d2703` | `lib/FreeInkDisplay`, `lib/XteinkDetect`, `lib/BoardConfig` | MIT, `lib/FreeInk-LICENSE.txt`. Preserve the local checked-refresh and BUSY-timeout recovery when updating. |
| esptool | 5.6.0 (via the platform) | `pio run -t upload`, backups | **Device writes need the `hardware-safety` skill.** |
| Debugger | OpenOCD-ESP32 0.12.0 (`20260831`) + `riscv32-esp-elf-gdb` 17.1.0 | via the platform | The C3's built-in USB-JTAG allows `pio debug` without a probe; not yet used on the X3. |
| Exception decoding | `Jason2866.esp-decoder` extension, or `monitor_filters = esp32_exception_decoder` | VS Code / `pio device monitor` | See the `debug-x3` skill. |
| Host tests | MinGW-w64 `g++` (C++17), plain `assert` | `tests/*_test.cpp` | `build-and-test` skill. |
| Digest tools | Python 3.12 in CI, **standard library only**, `unittest` | `tools/*_digest.py`, `tests/*_digest_test.py` | `add-digest-feed` skill. |
| Asset generators | Python 3.11+ with Pillow 13.0.0, OFL fonts | `tools/generate-*.py` | `regenerate-assets` skill. |
| Build-time codegen | `tools/generate-weather-codes-pio.py` (PlatformIO `pre:` script) | `extra_scripts` | Generates `src/weather_codes_generated.h`. |
| CI / hosting | GitHub Actions (SHA-pinned actions), GitHub Pages | `.github/workflows/tennis-digest.yml` | Hourly digests; `github-actions-hardening` skill. |
| Emulator | eink-qemu 0.12.2 (`qemu-system-riscv32 -machine x3`); driven by `tools/emulator.py` (QMP over TCP, Pillow) | README "Run in the X3 emulator", `tools/x3.ps1 capture`/`emulate` | The Windows archive needs SDL3 beside the binary. The emulator doesn't validate the real panel, timing or power. |

## Upgrading the platform or libraries

- Change the pinned URL/version in `platformio.ini` only on request. Read the
  pioarduino and arduino-esp32 release notes for breaking changes to Wi-Fi,
  HTTP client, sleep, GPIO hold and ADC.
- After an upgrade: `tools/x3.ps1 clean`, then `tools/x3.ps1 size` (rebuilds
  and shows the Flash/RAM/RTC change), run the tests and an offline
  `tools/x3.ps1 compare`, and say that panel, Wi-Fi, sleep/wake and buttons
  need a device check (`hardware-safety`).

## Candidate tools (not adopted; ask before adding)

| Tool | Value here | Cost / caution |
|---|---|---|
| CI job: `pio run -e x3` + host tests + digest tests on push/PR | Catches broken builds before flashing | New workflow; follow `github-actions-hardening` (read-only token, SHA pins). Must not touch the Pages job. |
| `pio check` (cppcheck / clang-tidy) | Static analysis of `src/` | Noisy on vendored `lib/`; scope it to `src`. |
| `monitor_filters = esp32_exception_decoder` and `monitor_speed = 115200` in `platformio.ini` | Decoded backtraces in `pio device monitor` | Harmless config change. |
| `pio run -t compiledb` | `compile_commands.json` for clangd/IntelliSense (already git-ignored) | None. |
| PlatformIO Inspect | Interactive memory view | `tools/x3.ps1 size` already covers Flash/RAM/RTC totals and the largest symbols. |
| clang-format with a checked-in `.clang-format` | Consistent style during refactors | Reformats files; adopt in one separate commit. |
| ruff (lint/format) for `tools/` | Python hygiene | Dev-only; CI still installs nothing. |
| PlatformIO `pio test` (Unity, native env) | Unified test runner | Would replace the current simple runner; only if the test suite grows. |
| OTA updates (second app slot exists) | Flash without USB | Changes the boot path and needs a rollback plan; hardware-validated only. |

Never introduce a new framework, RTOS pattern, JSON library or display
library without the user's agreement.
