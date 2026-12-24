# Project instructions

This repository contains an Arduino/ESP32-C3 dashboard for the Xteink X3.
Read `README.md` for setup, execution, hardware cautions, and the current
behavior. Inspect the source before relying on documentation: the physical
device path has not yet been validated.

## Code map

- `src/main.cpp`: board pins, endpoints, networking, data models and refresh,
  drawing, navigation integration, retained-cache conversion, and sleep.
- `src/navigation.h`: button ADC decoding, debouncing, and navigation state.
- `src/data_parse.h` and `src/news_text.h`: parsing and text helpers.
- `src/retained_dashboard.h`: bounded, checksummed RTC-memory snapshot.
- `src/x3_rtc.h`: validation and decoding of the hardware clock as UTC.
- `src/hebrew_font.h`: generated Hebrew bitmaps. Change the generator in
  `tools/generate-hebrew-font.ps1`, not individual glyphs; see the README.
- `tests/*_test.cpp`: standalone host-side assertion tests.

## Change and validation guidance

- Preserve stale-data behavior, bounded retained data, full-screen refresh,
  and timer/Power wake behavior unless the task explicitly changes them.
- Refresh runs in a FreeRTOS worker; dashboard publication and rendering
  share a mutex. Check both paths when modifying shared state.
- X3 GPIO mappings, ADC thresholds, RTC behavior, panel commands and wake
  behavior require physical-device validation. QEMU is not proof of hardware
  compatibility or battery life.
- The default Wi-Fi network is for QEMU and has no password. Never commit
  real Wi-Fi credentials, device flash backups, or generated build artifacts.
- Build with `pio run -e x3`; run the standalone tests as described in the
  README. Report when hardware or emulator validation was not performed.
- Do not flash, erase, change boot configuration, or restore a physical
  device without explicit authorization. A full backup and recovery plan
  should precede an authorized first flash.
