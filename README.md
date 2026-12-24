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

## Set up on a new machine

Install Git, Python 3, and
[PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html),
or use the recommended pioarduino VS Code extension. The command-line examples
below use PowerShell on Windows; use the corresponding paths and shell syntax on
other systems. Installing the platform and libraries on the first build needs
internet access.

Clone the repository and switch to its root:

```powershell
git clone https://github.com/guyker/xteink-x3-dashboard.git
Set-Location xteink-x3-dashboard
```

Verify that `pio --version` works in your terminal, then build:

```powershell
pio run -e x3
```

The firmware is written to `.pio\build\x3\firmware.bin`; the same build
directory also contains the bootloader and partition table. `platformio.ini`
selects the `x3` environment, ESP32-C3 board, 16 MB flash, Arduino framework,
and pioarduino platform release. The Adafruit GFX dependency is not pinned, so
future fresh installations may resolve a different version.

The `.pio` build directory and `emu` outputs are intentionally ignored by Git.
They must be rebuilt or recreated on the new machine. See `AGENTS.md` for a
short code map and instructions for coding agents.

## Code and runtime flow

1. `setup()` initializes the display and buttons, then checks the wake cause.
   A Power wake with a valid retained snapshot uses the saved data without
   fetching; a cold start or timer wake starts the refresh worker.
2. The worker marks existing data stale, connects Wi-Fi, reads the hardware
   RTC, then fetches current/daily and hourly weather, four market quotes, and
   three news feeds. HTTPS market/news requests are skipped if the RTC is
   invalid. Successful results are published to the dashboard under a mutex.
3. The main loop processes buttons, draws the dashboard or a detail view to a
   monochrome canvas, and sends a full update to the e-ink panel. It sleeps
   after refresh/rendering finishes, or after an interactive session is idle.
4. Before sleep, a bounded, checksummed subset of the data is saved in RTC
   memory. A timer or Power press wakes the ESP32 and restarts `setup()`.

The endpoints, Kfar Saba coordinates, Wi-Fi name, pins, and default sleep
interval are defined near the top of `src\main.cpp`. The detailed parsing,
navigation, retained-data and RTC helpers are in `src\`; `AGENTS.md` maps them.

## Run host tests

The standalone tests do not require a device, Arduino, or PlatformIO. Install a
host C++ compiler such as MinGW-w64 and ensure `g++` is on `PATH`. In PowerShell:

```powershell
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

These tests cover helper logic, not the hardware, network, display, or full
firmware integration.

## Run in the X3 emulator

Install an X3-capable [eink-qemu](https://github.com/serialx/eink-qemu):
obtain its `riscv32-softmmu` Windows build from its releases or build it using
the upstream instructions. Also clone its repository to obtain `mkflash.py`.
This project does not pin an emulator version; the command below was used
with a local build and may require adjustment for another release.

The example assumes the eink-qemu checkout is at `C:\dev\ai\eink-qemu` and
its Windows QEMU binary is at the path shown. Adjust both paths to match your
machine and run from this project's root after building:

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

## Physical X3: preparation and first test

**The firmware and these flashing steps have not yet been verified on a
physical X3.** A wrong image, partition table, or boot setting can make the
device unusable until recovered. Keep it charged and do not erase flash or
change security/eFuse settings as a troubleshooting shortcut.

1. Obtain the X3's data-capable magnetic USB cable, turn the device on, and
   connect it. Identify its actual COM port in Windows Device Manager. If no
   port appears, resolve the connection before proceeding.
2. Before writing anything, make and safely store a **full flash backup**.
   The community [X3 flashing guide](https://github.com/zocs/eink-quick-flasher/blob/main/X3-FLASHER-GUIDE-EN.md)
   describes a 16 MB backup and restore procedure. Verify the chip and flash
   size, check the backup completed successfully, and understand the restore
   procedure and any flash-encryption limitations for your device. Keep the
   backup outside the repository; it may contain private configuration.
3. Configure networking before building: the current code calls
   `WiFi.begin(WIFI_SSID)` with the emulator's open network and has no
   password configuration. A password-protected network requires a local
   code change. Do not commit credentials; use a private local configuration
   or a suitable isolated test network.
4. Confirm the X3 RTC is set to **UTC**. This firmware reads but does not set
   it. If the RTC is invalid, weather can update but secure market/news feeds
   are skipped. This repository does not yet provide an RTC-setting procedure.
5. After building and confirming the backup and recovery plan, inspect the
   build's upload configuration and the device's existing partition layout.
   Don't assume that writing only `firmware.bin` is sufficient or that a stock
   or OTA layout matches this build. If the upload method or recovery path is
   unclear, stop before flashing.

   **The following command writes device flash.** PlatformIO's upload target
   is an unverified starting point for a first hardware test; replace `COM3`
   with the detected port:

   ```powershell
   pio run -e x3 -t upload --upload-port COM3
   ```

   Check its output for errors.
6. Observe serial output at 115200 baud, for example
   `pio device monitor --port COM3 --baud 115200`. Check network connection,
   RTC errors, refresh completion, the displayed data, all navigation buttons,
   timed wake, and Power wake. Disconnect USB to assess battery use; neither
   emulator behavior nor a short USB-powered test establishes battery life.

The button ADC thresholds, Power wake, display waveform, RTC wiring and flash
procedure still need real-device confirmation. A successful build or emulator
run does not validate them.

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
