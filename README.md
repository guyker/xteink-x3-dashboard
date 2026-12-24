# Xteink X3 Dashboard

An ESP32-C3 e-ink dashboard for the Xteink X3, built with Arduino and
PlatformIO. It displays three stacked widgets:

- **Weather:** current conditions and a seven-day forecast for Kfar Saba, Israel,
  from Open-Meteo.
- **News:** Finance headlines from MarketWatch and Google News, and Hebrew
  news headlines from Ynet's RSS feed.
- **Stocks:** S&P 500, NASDAQ, NASDAQ 100, and TA-125 quotes from Yahoo Finance.

After refreshing the dashboard, the device enters deep sleep for 15 minutes,
then wakes, refreshes, and sleeps again. The interval starts after the refresh
and display update finish, not at a fixed clock time. The weather widget displays
the observation time returned by Open-Meteo; this is not a timestamp for all
widgets. If a refresh fails, previously fetched data is retained and marked
`STALE` (or `!` for individual market quotes); a feed with no previous data is
shown as unavailable.

## Navigation

Use Left or Up for previous, Right or Down for next, Confirm to open a
widget, and Back to return. In the emulator these are the arrow keys, Enter,
and Backspace or Escape. Navigation wraps at either end.

The first direction press selects Weather; when selection is hidden, the next
direction or Confirm press restores the last selected widget without opening
it. Back hides selection on the dashboard. The remembered selection lasts
only until restart. Each widget has one full-screen detail view; Back returns
to the selected widget. Direction keys have no action in the detail view.

- **Weather:** current conditions, a horizontal seven-day outlook, and 24
  hourly forecasts arranged in rows, including rain probability and wind.
- **News:** the leading MarketWatch and Google Finance stories and two Ynet
  stories, with source-provided summaries when available. Articles are not
  opened; some feeds provide only headlines.
- **Markets:** all four indices on one screen, including daily range, quote
  time in UTC, and up to five recent trading-day closing prices.

Press **Power** to wake the sleeping device for navigation (in the emulator,
press `P`). The other navigation buttons cannot wake it from deep sleep. After
30 seconds without navigation input, it returns to sleep; the next 15-minute
interval starts then. Release Power so the device can return to sleep. The
screen remains visible during sleep.

The device retains the displayed weather, forecasts, quotes, and the first two
stories and summaries per feed across deep sleep. A timed wake refreshes them;
a Power wake initially displays the retained data without a network refresh.
If a refresh fails, retained data is marked stale. Selection and detail view
are reset on wake. Screen updates use full e-ink refreshes. Button ADC
thresholds and Power wake still need validation on physical hardware.

## Build

Install [PlatformIO](https://platformio.org/install), then run from the project
directory:

```powershell
pio run -e x3
```

The firmware is written to `.pio\build\x3\firmware.bin`.

## Run in the X3 emulator

The following example assumes the X3-capable
[eink-qemu](https://github.com/serialx/eink-qemu) checkout is at
`C:\dev\ai\eink-qemu` and its Windows QEMU binary has already been built.
Adjust the paths as needed. From the project directory:

```powershell
New-Item -ItemType Directory -Force emu
python C:\dev\ai\eink-qemu\eink-qemu\mkflash.py .pio\build\x3 emu\hello-x3.bin
Copy-Item emu\hello-x3.bin emu\hello-x3.bin.run -Force

& C:\dev\ai\eink-qemu\build\qemu\bin\qemu-system-riscv32.exe `
  -global driver=timer.esp.timg,property=wdt_disable,value=true `
  -machine x3 `
  -drive file=emu\hello-x3.bin.run,if=mtd,format=raw `
  -serial null `
  -chardev stdio,id=cdc `
  -global driver=misc.esp32s3.usb_serial_jtag,property=chardev,value=cdc `
  -monitor none -display sdl `
  -icount shift=0,sleep=on `
  -nic user,model=esp32_wifi
```

The `.run` copy keeps QEMU's flash writes separate from the packaged image.
The timer watchdog is disabled **only in QEMU** because this emulator keeps
the CPU running during timed deep sleep, otherwise causing a watchdog reset.
This workaround can hide genuine watchdog faults in the emulator; the firmware
does not disable the hardware watchdog. Emulated sleep does not measure battery
usage and may still consume host CPU.
The firmware connects to the emulator's open `PICSimLabWifi` network; configure
network access in `src\main.cpp` before attempting to use another network.

## Notes

- Weather is fetched over HTTP and never sets the system clock. Market and
  news feeds use HTTPS with certificate verification. They get the time from
  the X3's battery-backed RTC, which must be set to UTC (QEMU uses the host
  clock). If the RTC cannot be read or its time is invalid, weather can still
  refresh, but market and news feeds are skipped until the clock is set.
- Quotes and headlines depend on third-party feeds and may be delayed or
  unavailable. Hebrew rendering supports Hebrew letters, common punctuation
  and left-to-right Latin and numeric runs; it is not a full Unicode
  bidirectional implementation.
- Build output and emulator images are ignored by Git.

The Hebrew glyphs are derived from Noto Sans Hebrew. Its license is included in
`fonts\NotoSansHebrew-OFL.txt`. To regenerate the fixed-baseline bitmaps on
Windows, supply a Noto Sans Hebrew TrueType font to
`tools\generate-hebrew-font.ps1 -FontPath <path-to-font>`.
