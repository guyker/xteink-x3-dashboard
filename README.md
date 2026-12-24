# Xteink X3 Dashboard

An ESP32-C3 e-ink dashboard for the Xteink X3, built with Arduino and
PlatformIO. It displays three stacked widgets:

- **Weather:** current conditions and a seven-day forecast for Kfar Saba, Israel,
  from Open-Meteo.
- **News:** Finance headlines from MarketWatch and Google News, and Hebrew
  news headlines from Ynet's RSS feed.
- **Stocks:** S&P 500, NASDAQ, NASDAQ 100, and TA-125 quotes from Yahoo Finance.

The dashboard refreshes its data every 15 minutes. The weather widget displays
the observation time returned by Open-Meteo; this is not a timestamp for all
widgets. If a refresh fails, previously fetched data is retained and marked
`STALE` (or `!` for individual market quotes); a feed with no previous data is
shown as unavailable.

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
The firmware connects to the emulator's open `PICSimLabWifi` network; configure
network access in `src\main.cpp` before attempting to use another network.

## Notes

- Weather is fetched over HTTP. Its timestamp initializes the system clock
  when it has not otherwise been set; market and news feeds use HTTPS with
  certificate verification.
- Quotes and headlines depend on third-party feeds and may be delayed or
  unavailable. Hebrew rendering supports Hebrew letters, common punctuation
  and left-to-right Latin and numeric runs; it is not a full Unicode
  bidirectional implementation.
- Build output and emulator images are ignored by Git.

The Hebrew glyphs are derived from Noto Sans Hebrew. Its license is included in
`fonts\NotoSansHebrew-OFL.txt`. To regenerate the fixed-baseline bitmaps on
Windows, supply a Noto Sans Hebrew TrueType font to
`tools\generate-hebrew-font.ps1 -FontPath <path-to-font>`.
