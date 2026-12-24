# Xteink X3 Dashboard

An ESP32-C3 e-ink weather dashboard for the Xteink X3, built with Arduino and
PlatformIO. The screen is used in **landscape** (792 x 528) and shows Kfar
Saba, Israel weather from Open-Meteo:

- **Current conditions:** a band with a large condition icon and ~120 px
  temperature digits, the condition name, feels-like and today's high/low,
  plus humidity, wind and current precipitation.
- **Next 24 hours:** a full-width chart with the temperature line drawn over
  hourly rain-chance bars.
- **Seven-day strip:** day, icon, high/low and maximum rain chance.

After refreshing, the device enters deep sleep for 15 minutes, then wakes,
refreshes, and sleeps again. The interval starts after the refresh and display
update finish, not at a fixed clock time. The header shows the observation time
returned by Open-Meteo. If a refresh fails, previously fetched data is kept and
marked with an `OFFLINE - LAST DATA` badge (or `STALE` for the hourly data);
data that has never been fetched is shown as unavailable.

### Orientation

The image is rotated for a device turned a quarter turn
**counter-clockwise** from portrait. If it appears upside down on your device,
build with `-DX3_ROTATE_CLOCKWISE=1` (for example by adding it to
`build_flags` in `platformio.ini`). This choice has not been checked on a
physical X3.

## Navigation

Confirm (Enter in the emulator) opens a full-screen **Next 24 hours** detail
view: a labelled temperature curve, icons every three hours, rain-chance
bars with percentages, and wind. Back (Backspace or Escape) returns to the dashboard. Previous and Next
(arrow keys) switch between the two views.

Press **Power** to wake the sleeping device for navigation (in the emulator,
press `P`). The other buttons cannot wake it from deep sleep. After 30 seconds
without input, it returns to sleep; the next 15-minute interval starts then.
Release Power so the device can return to sleep. The screen remains visible
during sleep.

The displayed current, daily and hourly weather are retained across deep sleep
in a bounded, checksummed RTC-memory snapshot. A timed wake refreshes them; a
Power wake initially displays the retained data without a network refresh. The
view returns to the dashboard on wake. Screen updates use full e-ink refreshes.
Button ADC thresholds and Power wake still need validation on physical hardware.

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
2. The worker marks existing data stale, connects Wi-Fi, then fetches
   current/daily and hourly weather over HTTP. Successful results are
   published to the dashboard under a mutex.
3. The main loop processes buttons, draws the dashboard or the 24-hour view
   to a landscape monochrome canvas, rotates it to the panel's native
   orientation, and sends a full update to the e-ink panel. It sleeps
   after refresh/rendering finishes, or after an interactive session is idle.
4. Before sleep, a bounded, checksummed subset of the data is saved in RTC
   memory. A timer or Power press wakes the ESP32 and restarts `setup()`.

The endpoints, Kfar Saba coordinates, Wi-Fi name, pins, sleep interval and
rotation option are defined near the top of `src\main.cpp`. The parsing,
navigation, orientation and retained-data helpers are in `src\`; `AGENTS.md`
maps them.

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
4. After building and confirming the backup and recovery plan, inspect the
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
5. Observe serial output at 115200 baud, for example
   `pio device monitor --port COM3 --baud 115200`. Check network connection,
   refresh completion, screen orientation, the displayed data, all navigation buttons,
   timed wake, and Power wake. Disconnect USB to assess battery use; neither
   emulator behavior nor a short USB-powered test establishes battery life.

The button ADC thresholds, Power wake, display waveform, landscape rotation
and flash procedure still need real-device confirmation. A successful build or emulator
run does not validate them.

## Notes

- Weather is fetched over plain HTTP from Open-Meteo; the device does not need
  a valid clock. Forecasts may be delayed or unavailable.
- In the emulator the panel console stays portrait; turn screenshots 90
  degrees counter-clockwise to see the landscape layout.
- Build output and emulator images are ignored by Git.

The temperature digits are generated from Inter Bold. Its license is included
in `fonts\Inter-OFL.txt`. To regenerate `src\large_digits.h`, install Pillow
and run `python tools\generate-large-digits.py <path-to-Inter.ttf>`.
