---
name: deploy
description: >-
  Everything after the code is written, for the Xteink X3: build, test, check
  in the emulator, back up the device, flash new code from git (origin/main
  or this checkout) or a given image, verify, read the boot log, roll back or
  restore, and report what runs on the device. Any combination, e.g. "build
  and test", "flash main to the device", "deploy my changes", "back up the
  X3", "verify the backup", "what's on the device", "roll back", "restore",
  "serial log", "is it working on the device". Drives tools\x3.ps1 and
  tools\x3-device.ps1.
---

# Deploy and device operations

Two scripts, run from the repository root:

- `tools\x3.ps1`: build, test and emulator. It never touches a device.
- `tools\x3-device.ps1`: the device. Run `Get-Help tools\x3-device.ps1` for
  the full option list.

The `hardware-safety` rules apply to anything that touches the X3, and this
skill puts them into practice.

## Golden rules

1. **Ask before touching the device.** That includes reads (`info`,
   `backup`, `log`). Ask once per request, and list every step that will
   touch the device.
2. **Writes need the typed word.**
   - `flash` and `deploy` need `FLASH`; `restore` needs `RESTORE`.
   - Ask for the word with `ask_user` (free text), then pass the user's
     answer unchanged as `-ConfirmWord`.
   - Never fill the word in yourself, reuse it from an earlier request, or
     add it when the user didn't type it.
   - If the user runs the command in their own terminal, the script prompts
     them directly.
3. **Never work around a refusal.** When the script refuses (no golden
   backup, a partition table that differs, the device booting `ota_1`, an
   image too large, the wrong chip), stop, explain the reason and offer the
   matching recipe below.
   - Don't use `pio run -t upload`, raw `esptool write-flash`, `erase-flash`,
     eFuse commands or otadata writes as a shortcut.
4. **Wake the device first.** A sleeping X3 has no USB port. A Power press
   keeps it on USB for only about 30 s (`interactive_idle_seconds`), and a
   timed wake stays on USB only while it fetches. The script has to connect
   within that window, so:
   - Start the command first, then tell the user: "connect the cable and
     press Power now". `deploy` connects before it builds; other commands
     connect right away.
   - Never check `ports` and then start a separate command: the X3 may be
     asleep again by the time it runs.
   - Use `-WaitSeconds 3600` when the user may miss the window. With the
     default `wake_schedule.json`, a timed wake comes every 15-30 minutes
     (up to 60 at night or in steady weather), and the script catches it
     without a press.
   - Once connected, the script keeps the chip in its bootloader between
     steps, including the build, and restarts it at the end.
5. **Keep secrets out of the repo.**
   - Backups live in `%USERPROFILE%\x3-backups\<mac>\`, outside the repo.
   - Never commit or print backups or `wifi_config.local.h`.

## Pick the recipe

| The user wants | Recipe |
|---|---|
| Build / test / "does it compile" | A |
| See the screens before flashing | B |
| New code from git on the device ("flash main", "deploy") | C |
| Flash this checkout's changes | C with `-Source current` |
| Flash a specific `.bin` | D |
| First-time setup, or the golden backup is missing | E |
| Back up / verify a backup | F |
| What's on the device / status | G |
| Roll back the last flash / full recovery | H |
| Serial log / check it works | I |
| Only `tools/*_digest.py`, configs or the workflow changed | J (no flash) |

Combine recipes in order: for example "test, screenshot, then flash" is A,
then B, then C with `-SkipTests`.

### A. Build and test (no device)

- Build and test: `tools\x3.ps1 check`.
- Build only: `tools\x3.ps1 build`.
- Test only: `tools\x3.ps1 test`.
- Sizes: `tools\x3.ps1 size`. The app must fit the 2 MB slot, and all the
  RTC snapshots together must fit in 8 KB.

The `build-and-test` skill covers failures and reporting.

### B. Emulator check (no device)

- Screenshots: `tools\x3.ps1 capture all`.
- To see what a change does to the screens: run
  `tools\x3.ps1 compare -Baseline -Offline` on the old code, then
  `tools\x3.ps1 compare -Offline` on the new code.
- The `capture-screens` skill covers both. This step is optional; suggest it
  after drawing changes.

### C. Deploy from git (the common case)

1. **Choose the source.** Ask the user:
   - `main` (the default) fetches `origin/main` into `.cache\deploy\main` and
     builds it clean.
   - `current` builds this checkout, including any uncommitted changes.

   Show what will go on the device: run `git fetch origin main` and
   `git log --oneline -5 origin/main`. Also show the last deployed commit,
   which `tools\x3-device.ps1 backups` prints from the deploy log.
2. **Check the prerequisites.** You need:
   - A Wi-Fi config at `%USERPROFILE%\x3-config\wifi_config.local.h`, or a
     local file passed with `-WifiConfig`. The ignored checkout header and the
     old backup-directory header are migration fallbacks. Without one, the
     script refuses unless open emulator Wi-Fi was explicitly requested. Never
     ask for credentials in chat.
   - Optionally, a device profile at `%USERPROFILE%\x3-config\device_profile.json`
     or passed with `-Profile`. See "Device build profiles" in the README.
   - A golden backup (recipe E).
   - A charged device on the data cable.
3. **Get authorization.** Use one `ask_user` with:
   - the source (`main` or `current`)
   - whether to run the tests (yes by default)
   - a free-text field: "Type FLASH to write the device"
4. **Run it** (this takes several minutes):

   ```powershell
   tools\x3-device.ps1 deploy -Source main -ConfirmWord <typed> -WaitSeconds 300
   ```

   Run it with a long `initial_wait`. Tell the user to press Power right
   after the command starts, not after the build.
   - The output is long. Send all of it to a log file (`*> <file>`) and
     summarize that file afterwards.
   - Never cut the output short with `Select-Object -First` or similar: that
     stops the script partway through the deploy.
5. **What the script does, in order** (each step stops the deploy if it
   fails):
   1. Connects to the X3 and holds it in its bootloader.
   2. Builds, then runs `tools\x3.ps1 check` (or only `build` with
      `-SkipTests`). If this fails, the X3 is restarted.
   3. Checks the image: its size, the ESP magic byte, the ESP32-C3 chip id and
      the app description.
   4. Checks the chip: ESP32-C3 with 16 MB of flash.
   5. Checks that a golden backup exists and still matches its SHA-256.
   6. Checks that the partition table equals `partitions.csv`.
   7. Checks that otadata boots `ota_0`.
   8. Backs up the current app and verifies the backup.
   9. Asks for `FLASH`.
   10. Writes the app at `0x10000` and verifies it.
   11. Restarts the device.
   12. Adds an entry to `deploy-log.jsonl`.
   13. Captures 120 s of serial log, with a summary.
6. **Report** using the format in "Report" below.
7. **New dashboard or feed?** Check that its JSON on GitHub Pages returns 200
   (for example `https://guyker.github.io/xteink-x3-dashboard/wsl.json`).
   - A feed added in the deployed commits appears only after
     `.github/workflows/tennis-digest.yml` next runs (hourly). Until then
     the log shows `HTTP error ... status=404` and the dashboard has no data.
   - Offer to start it now: `gh workflow run tennis-digest.yml`.

### D. Flash an existing image

```powershell
tools\x3-device.ps1 flash [-Image path\to\firmware.bin] -ConfirmWord <typed>
```

- Without `-Image`, it flashes `.pio\build\x3-device\firmware.bin` and records the
  current commit.
- It runs the same checks, backup and log as C.
- Warn the user if the build might be stale or was made without a Wi-Fi
  config.

### E. First-time setup / golden backup

1. Check the connection: `tools\x3-device.ps1 ports` (the X3 is marked
   `X3?`), then `tools\x3-device.ps1 info`.
2. Make the golden backup: `tools\x3-device.ps1 backup -Full`.
   - This reads all 16 MB, verifies it against the device and records the
     SHA-256. It takes a few minutes.
   - It's needed once per device. Every flash requires it.
   - Suggest the user also copies the backup folder to a second drive.
3. Explain recovery: `restore <full-...bin>` writes the whole backup back.
   - The community guide (zocs/eink-quick-flasher `X3-FLASHER-GUIDE-EN.md`)
     covers recovery when the USB port no longer appears.

### F. Backups and verification

- `backup -Full` takes a new full backup.
- `backup` takes an app-slot backup. `flash` makes one automatically.
- `backups` lists the backups and re-hashes them. It needs no device.
- `verify <file>` compares a backup or image with the device's flash. Use it
  to show that a backup still matches, or that an image is the one running.

### G. Status

`tools\x3-device.ps1 info` shows:

- the chip, MAC and flash size
- the partition table compared with `partitions.csv`
- the active app slot
- the backups and the last write from the deploy log

The deploy log records what was flashed but not later physical changes. To
confirm a specific image is running, use `verify <image>`.

### H. Roll back or recover

- **Previous app:** run `tools\x3-device.ps1 restore <x3-backups\<mac>\app0-...bin> -ConfirmWord <typed RESTORE>`.
  The `appBackup` field of the last deploy-log entry names the file.
- **Full recovery:** run `restore <full-...bin>`. Use it only when the app
  backup doesn't help, because it rewrites everything, including NVS.
- The script refuses backups from a different MAC and files whose hash
  changed.

### I. Logs and on-device checks

- `tools\x3-device.ps1 log -Seconds 180` saves the serial output to
  `.cache\device\` and summarizes it: boot, Wi-Fi, refresh complete, screen
  refreshed, sleep, and any errors.
  - The log stops when the device sleeps. Press Power to watch another wake.
- `tools\x3-device.ps1 monitor` is interactive. Open it in a `terminal`
  canvas so the user can see it.
- The `debug-x3` skill decodes crashes and odd log lines.
- After a flash, list the checks only the user can do:
  - orientation and every dashboard
  - every button: Next, Previous, Confirm, Back and Power
  - a timed wake (wake cause 4) and a Power wake (cause 7)
  - battery behavior with USB unplugged, over hours

### J. Digest-only changes

- Changes to `tools/*_digest.py`, the configs or the workflow don't need a
  flash.
- They go live when `.github/workflows/tennis-digest.yml` next runs on `main`
  (hourly).
- Check the run with `gh run list --workflow tennis-digest.yml -L 3`. The X3
  picks up the new JSON on its next timed refresh.

## When the script refuses

| Message | Meaning and next step |
|---|---|
| No X3 USB port found | The device is asleep, the cable is charge-only, or the X3 is off. Start the command again and have the user press Power while it waits, or use `-WaitSeconds 3600` to catch a timed wake. `ports` lists what Windows sees. |
| Several Espressif ports | Ask which one, then pass `-Port COMx`. |
| No verified full backup | Run recipe E first. |
| Partition table differs | The device has a different layout (for example, stock firmware). App-only flashing is untested there. Stop and discuss with the user; don't write the bootloader or table. |
| Device boots ota_1 | An image at `0x10000` wouldn't run. Stop. Show `info`, explain, and let the user decide (for example, restoring the golden backup). Don't write otadata. |
| Not an application image | The file is a bootloader or a merged `firmware.factory.bin`. Use `firmware.bin`. |
| Image is larger than the slot | Run `tools\x3.ps1 size` and shrink the firmware. |
| Example network name / no Wi-Fi config | See C step 2. |

## Report

End every run with:

- **Steps:** what ran, its result and how long it took.
- **Version:** the commit and source deployed, plus the image size and the
  share of the slot it uses.
- **Backup:** the path of the backup made.
- **Log:** the log summary lines and the log file path.
- **Not validated:** what still needs a physical check, or anything else
  that wasn't checked.

Say plainly when nothing touched the device.
