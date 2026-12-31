---
name: hardware-safety
description: >-
  Mandatory gate before anything that touches a physical Xteink X3: flashing,
  uploading, erasing, backup/restore, esptool, eFuse or boot/partition changes,
  serial monitoring, and before claiming hardware behavior (GPIO, button ADC
  thresholds, panel commands, rotation, deep sleep, wake, battery life) works.
  Use for "flash", "upload", "pio run -t upload", "esptool", "COM port", or
  "does it work on the device".
---

# Hardware safety for the X3

A wrong image, partition table or boot setting can leave the device unusable
until it's recovered. Firmware behavior has been partly checked on **one** X3
(UC8279 panel). See README "Physical X3: preparation and first test".

## Rules

1. **No device writes without explicit authorization in this conversation.**
   That covers `pio run -t upload`, `esptool write_flash/erase_flash`, eFuse or
   security commands, partition or bootloader writes, and restores. Reading
   (serial monitor, `esptool flash_id`, `read_flash` for a backup) still needs
   the user's go-ahead because it uses their device.
2. **A full backup comes first.** A verified 16 MB flash backup, stored outside
   the repository, plus a known restore procedure (community guide: zocs/eink-quick-flasher
   `X3-FLASHER-GUIDE-EN.md`). Without both, stop. `tools\x3-device.ps1 backup
   -Full` makes and verifies it; the `deploy` skill covers every device step.
3. **Check the layout, not just the image.** `partitions.csv` has two 2 MB app
   slots. The tested update wrote only the application at `0x10000` on a
   device with that layout. `pio run -t upload` can write several regions.
   Compare the device's partition table and the binary size before suggesting it.
4. **Never** erase flash, change eFuses or security, or turn on flash
   encryption as a troubleshooting shortcut.
5. **Never commit** device backups, `src/wifi_config.local.h`, credentials or
   build outputs (`.pio/`, `emu/`, `.cache/` are ignored).

## What needs a physical check (say so when it hasn't been done)

GPIO and pin mapping, button ADC thresholds in `src/navigation.h`
(`decodePrimary`/`decodeSecondary`), landscape rotation (`X3_ROTATE_CLOCKWISE`),
panel commands in `lib/FreeInkDisplay`, controller detection, timer and Power
wake, the GPIO13 power-latch hold (`X3_HOLD_POWER_LATCH`), the BQ27220 gauge and battery life. A
successful `pio run`, host tests or a QEMU run don't prove any of these.

## Suggested on-device check (only once authorized)

1. `pio device monitor --port <COMx> --baud 115200` and read the boot line
   (reset reason and wake cause: 4 = timer, 7 = Power/GPIO, 0 = cold boot).
2. Check Wi-Fi, refresh completion, orientation, every dashboard, every
   button (Next, Prev, Confirm, Back, Power), timed wake and Power wake.
3. Judge battery use only with USB disconnected, over a long run.
