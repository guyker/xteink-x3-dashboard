# Project instructions

This repository contains an Arduino/ESP32-C3 dashboard for the Xteink X3.
Read `README.md` for setup, execution, hardware cautions, and the current
behavior. Inspect the source before relying on documentation: hardware
behavior has only been partially validated on one X3.

## Code map

- `src/main.cpp`: board pins, endpoints, networking, weather models and
  refresh, landscape drawing and icons, navigation, retained-cache
  conversion, panel output and sleep.
- `src/navigation.h`: button ADC decoding, debouncing, and the two views.
- `src/data_parse.h`: JSON array, date and wind-direction helpers.
- `src/outdoor_activity.h`: next-hour forecast coverage and outdoor status rules.
- `src/insights.h`: alert-bar warnings and priority, AQI category and trend,
  rain summary, daylight text and pill-row fitting.
- `src/timeline.h`: sun days, rail darkness and chart hazard windows.
- `src/landscape.h`: landscape canvas to panel glass mapping.
- `src/wifi_config.h`: emulator default and ignored local Wi-Fi configuration.
- `lib/`: pinned FreeInk display and controller-detection sources.
- `src/retained_dashboard.h`: bounded, checksummed RTC-memory snapshot.
- `src/large_digits.h`: generated temperature font. Change
  `tools/generate-large-digits.py`, not the header; see the README.
- `src/moon.h`: moon phase, illuminated fraction and moonrise/moonset
  crossings from UTC minutes.
- `src/calendar_events.h`: Hebcal JSON parsing, US holiday rules, built-in
  notable dates, event icons and the day's event order.
- `src/weekend.h`: Friday/Saturday part of the day for the header weekend icon.
- `src/hebrew_text.h`: UTF-8 Hebrew to HebrewSans codes in visual order.
- `src/hebrew_font.h`, `src/event_icons.h`: generated. Change
  `tools/generate-hebrew-font.py` or `tools/generate-event-icons.py`.
- `src/schedule.h`: fixed refresh minutes, slower local-time periods, retry delays after failures and
  HTTP Date parsing for the clock.
- `src/pressure_history.h`: rolling 24-hour pressure history kept across sleep.
- `src/battery.h`: BQ27220 registers, charge decoding and gauge fill width.
- `tests/*_test.cpp`: standalone host-side assertion tests.

## Change and validation guidance

- Preserve stale-data behavior, bounded retained data, full-screen refresh,
  the refresh schedule and retry ladder, and timer/Power wake behavior unless the task explicitly changes them.
- Refresh runs in a FreeRTOS worker; dashboard publication and rendering
  share a mutex. Check both paths when modifying shared state.
- X3 GPIO mappings, ADC thresholds, landscape rotation, panel commands and
  wake behavior require physical-device validation. QEMU is not proof of hardware
  compatibility or battery life.
- The default Wi-Fi network is for QEMU and has no password. Never commit
  real Wi-Fi credentials, device flash backups, or generated build artifacts.
- Build with `pio run -e x3`; run the standalone tests as described in the
  README. Report when hardware or emulator validation was not performed.
- Do not flash, erase, change boot configuration, or restore a physical
  device without explicit authorization. A full backup and recovery plan
  should precede an authorized first flash.
