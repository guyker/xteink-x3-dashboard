"""Run the X3 firmware in the eink-qemu emulator and capture dashboards as PNGs.

usage:
  python tools/emulator.py capture [VIEW ...] [--out DIR] [--offline] [--battery PCT]
  python tools/emulator.py run [--offline] [--battery PCT]
  python tools/emulator.py diff BEFORE_DIR AFTER_DIR [--out DIR]

VIEW is weather (or main), outside, hourly, sport, surf, trends, prediction, markets,
tech, wsl or all; the default is weather. Names match viewName() in src/views.cpp, so a new
dashboard can be captured by its name without changing this script.

capture boots the latest build headless (cold boot, so every dashboard is
fetched over the emulator's NAT network), waits for the first deep sleep,
presses Power, navigates with the emulated buttons and saves one landscape
PNG per view (default .cache/screens/). run opens the emulator's SDL window
for manual use: arrows, Enter, Backspace and P. diff compares same-named
captures in two folders and writes before | after | highlighted images.

Requirements: a build in .pio/build/x3 (pio run -e x3), an eink-qemu checkout
with a native build (https://github.com/serialx/eink-qemu) whose root is in
the EINK_QEMU environment variable or --eink-qemu, and Pillow for capture.
The emulator does not validate the real panel, button thresholds, timing or power.
"""
import argparse
import json
import os
import shutil
import socket
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, ".pio", "build", "x3")
WORK = os.path.join(ROOT, ".cache", "emu")
WEATHER_VIEWS = ("Weather", "Outside", "Hourly", "Surf")
ALIASES = {"main": "Weather", "dashboard": "Weather", "24h": "Hourly", "atp": "Sport",
           "tennis": "Sport", "thenhere": "ThenHere", "then-here": "ThenHere"}
ALL = (*WEATHER_VIEWS, "Sport", "Trends", "Prediction", "Markets",
       "Tech", "Wsl", "Diary", "ThenHere")
# Emulated X3 keys -> firmware actions (Navigation::decodePrimary).
KEYS = {"next": "right", "previous": "left", "confirm": "confirm", "back": "back"}


def fail(message):
    sys.exit(f"emulator: {message}")


QEMU_ERRORS = os.path.join(WORK, "qemu.err")


def qemu_errors():
    """The end of QEMU's error output, to explain an exit or a failed start."""
    try:
        with open(QEMU_ERRORS, encoding="utf-8", errors="replace") as f:
            lines = f.read().strip().splitlines()
    except OSError:
        return ""
    return ("\nQEMU said:\n  " + "\n  ".join(lines[-15:])) if lines else ""


def eink_qemu(path):
    root = path or os.environ.get("EINK_QEMU")
    if not root:
        fail("set EINK_QEMU to your eink-qemu checkout, or pass --eink-qemu")
    exe = "qemu-system-riscv32.exe" if os.name == "nt" else "qemu-system-riscv32"
    for candidate in (os.path.join(root, "build", "qemu", "bin", exe),
                      os.path.join(root, "build", exe), os.path.join(root, "bin", exe)):
        if os.path.exists(candidate):
            mkflash = os.path.join(root, "eink-qemu", "mkflash.py")
            if not os.path.exists(mkflash):
                fail(f"mkflash.py not found under {root}")
            return candidate, mkflash
    fail(f"no {exe} under {root} (build eink-qemu first)")


def package(mkflash):
    firmware = os.path.join(BUILD, "firmware.bin")
    if not os.path.isfile(firmware):
        fail("no firmware build; run: pio run -e x3")
    with open(firmware, "rb") as image:
        if b"X3 stock emulator image\0" not in image.read():
            fail("not a stock emulator image; rebuild with pio run -e x3")
    os.makedirs(WORK, exist_ok=True)
    image = os.path.join(WORK, "flash.bin")
    subprocess.run([sys.executable, mkflash, BUILD, image], check=True,
                   stdout=subprocess.DEVNULL)
    run = image + ".run"  # QEMU writes to flash; keep the packaged image clean.
    shutil.copyfile(image, run)
    return run


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def qemu_args(qemu, flash, args, headless, log=None, port=None):
    result = [qemu, "-global", "driver=timer.esp.timg,property=wdt_disable,value=true",
              "-machine", "x3", "-drive", f"file={flash},if=mtd,format=raw",
              "-serial", "null",
              "-global", "driver=misc.esp32s3.usb_serial_jtag,property=chardev,value=cdc",
              "-icount", "shift=0,sleep=on",
              "-nic", "none" if args.offline else "user,model=esp32_wifi"]
    if args.battery is not None:
        result += ["-global", f"bq27220.soc={args.battery}"]
    if headless:
        result += ["-chardev", f"file,id=cdc,path={log}", "-display", "none",
                   "-qmp", f"tcp:127.0.0.1:{port},server,wait=off"]
    else:
        result += ["-chardev", "stdio,id=cdc", "-monitor", "none", "-display", "sdl"]
    return result


class Qmp:
    def __init__(self, port, process):
        deadline = time.time() + 15
        while True:
            try:
                self.sock = socket.create_connection(("127.0.0.1", port), timeout=10)
                break
            except OSError:
                if process.poll() is not None:
                    fail("the emulator exited before it could be controlled" + qemu_errors())
                if time.time() > deadline:
                    fail("could not connect to the emulator's QMP socket" + qemu_errors())
                time.sleep(0.2)
        self.file = self.sock.makefile("rwb")
        self._read()  # Greeting.
        self.call("qmp_capabilities")

    def _read(self):
        line = self.file.readline()
        if not line:
            fail("the emulator closed its QMP connection")
        return json.loads(line)

    def call(self, command, **arguments):
        message = {"execute": command}
        if arguments:
            message["arguments"] = arguments
        self.file.write(json.dumps(message).encode() + b"\n")
        self.file.flush()
        while True:
            reply = self._read()
            if "error" in reply:
                fail(f"{command}: {reply['error'].get('desc')}")
            if "return" in reply:
                return reply["return"]

    def press(self, key, hold_ms=150):
        path = "/machine/x3-keys"
        self.call("qom-set", path=path, property=key, value=True)
        time.sleep(hold_ms / 1000)
        self.call("qom-set", path=path, property=key, value=False)


class Session:
    """The firmware's serial log, read from a growing file."""

    def __init__(self, log, process):
        self.log, self.process, self.mark = log, process, 0

    def text(self):
        try:
            with open(self.log, encoding="utf-8", errors="replace") as f:
                return f.read()
        except OSError:
            return ""

    def wait(self, pattern, timeout, start=None):
        """Index just past `pattern` found after `start` (default: the mark)."""
        start = self.mark if start is None else start
        deadline = time.time() + timeout
        while time.time() < deadline:
            if self.process.poll() is not None:
                fail("the emulator exited; see " + self.log + qemu_errors())
            index = self.text().find(pattern, start)
            if index >= 0:
                return index + len(pattern)
            time.sleep(0.2)
        raise TimeoutError(f"timed out waiting for '{pattern}'; see {self.log}")

    def line_after(self, prefix, start, timeout):
        end = self.wait(prefix, timeout, start)
        text = self.text()
        newline = text.find("\n", end)
        return text[end:newline if newline >= 0 else len(text)].strip(), end


def canonical(name):
    lowered = name.lower()
    if lowered in ALIASES:
        return ALIASES[lowered]
    return lowered[:1].upper() + lowered[1:]


def capture(args):
    try:
        from PIL import Image
    except ImportError:
        fail("capture needs Pillow: pip install pillow")
    views = []
    for name in args.views or ["weather"]:
        views += list(ALL) if name.lower() == "all" else [canonical(name)]
    qemu, mkflash = eink_qemu(args.eink_qemu)
    flash = package(mkflash)
    out = os.path.abspath(args.out)
    os.makedirs(out, exist_ok=True)
    log = os.path.join(WORK, "serial.log")
    if os.path.exists(log):
        os.remove(log)
    port = free_port()
    # A file, not a pipe: nothing reads QEMU's output while it runs, and a full
    # pipe would block it.
    errors = open(QEMU_ERRORS, "wb")
    process = subprocess.Popen(qemu_args(qemu, flash, args, True, log, port),
                               stdout=subprocess.DEVNULL, stderr=errors)
    session = Session(log, process)
    saved = []
    try:
        qmp = Qmp(port, process)
        print("emulator: cold boot, fetching every dashboard...")
        session.mark = session.wait("Sleeping for", args.timeout)
        boot = "X3 landscape dashboard boot"

        def shown():
            """The view last sent to the panel; the glass keeps it during sleep."""
            text = session.text()
            index = text.rfind("Display: rendering ")
            if index < 0:
                return None
            line = text[index + len("Display: rendering "):].split("\n", 1)[0]
            return line.strip().rstrip(".")

        def asleep():
            text = session.text()
            return text.rfind("Sleeping for") > text.rfind(boot)

        def wake():
            # Navigate as soon as the firmware is up: a Power wake draws at once on
            # a button press, while a refresh it started (offline: a 30 s Wi-Fi
            # timeout) may outlast its 30 s idle timer and send it back to sleep.
            start = len(session.text())
            qmp.press("power", 300)
            session.mark = session.wait("Wake: ", 60, start)

        def settle():
            """Wait for a refresh started by this wake and the redraw after it."""
            text = session.text()
            start = text.rfind(boot)
            if "Refresh: none" not in text[start:] and "Refresh complete" not in text[start:]:
                session.wait("Refresh complete", args.timeout, start)
            deadline = time.time() + 6
            while time.time() < deadline:
                text = session.text()
                last = text.rfind("Display: rendering ")
                if last > start and text.find("Display: refresh call completed.", last) < 0:
                    session.wait("Display: refresh call completed.", 60, last)
                    deadline = time.time() + 6
                time.sleep(0.5)
            session.mark = len(session.text())

        def press(action):
            before = shown()
            for hold_ms in (300, 600, 1200, 300, 600):
                if asleep():
                    wake()
                start = len(session.text())
                # A press counts after 35 ms of guest time (Navigation::Debouncer); a
                # busy guest can run slower than real time, so hold longer and retry.
                qmp.press(KEYS[action], hold_ms)
                try:
                    line, end = session.line_after("Navigation: action ", start, 8)
                    break
                except TimeoutError:
                    continue
            else:
                fail(f"the firmware ignored the {action} button; see {session.log}")
            target = line.rsplit("-> ", 1)[-1].rstrip(".")
            if target != before:
                _, end = session.line_after(f"Display: rendering {target}", end, 120)
                session.wait("Display: refresh call completed.", 60, end)
            session.mark = end
            return target

        for view in views:
            current = shown()
            if view == "Weather":
                if current != "Weather":
                    current = press("next")
            else:
                action = "previous" if view in WEATHER_VIEWS else "confirm"
                for _ in range(len(ALL) + 4):
                    if current == view:
                        break
                    current = press(action)
            if current != view:
                fail(f"could not reach '{view}' (now on '{current}'); check viewName()")
            settle()
            if shown() != view:
                fail(f"the screen changed to '{shown()}' before the capture")
            path = os.path.join(out, view.lower() + ".png")
            raw = os.path.join(WORK, "screendump.png")
            qmp.call("screendump", filename=raw, device="panel", format="png")
            image = Image.open(raw)
            # The panel is portrait glass; the firmware draws landscape rotated
            # for a device turned counter-clockwise (X3_ROTATE_CLOCKWISE=0).
            image.rotate(-90 if args.clockwise else 90, expand=True).save(path)
            saved.append(path)
            print(f"emulator: saved {os.path.relpath(path, ROOT)}")
    except TimeoutError as error:
        fail(str(error))
    finally:
        process.kill()
        process.wait()
        errors.close()
    if not saved:
        fail("nothing captured")


def diff(args):
    """Compare same-named PNGs in two folders; write side-by-side diff images."""
    try:
        from PIL import Image, ImageChops
    except ImportError:
        fail("diff needs Pillow: pip install pillow")
    names = sorted(n for n in os.listdir(args.after) if n.lower().endswith(".png"))
    if not names:
        fail(f"no PNG files in {args.after}")
    os.makedirs(args.out, exist_ok=True)
    changed = 0
    print(f"{'view':<10} {'result':<10} {'pixels':>8}  changed area (x0,y0)-(x1,y1)")
    for name in names:
        view = os.path.splitext(name)[0]
        before_path = os.path.join(args.before, name)
        if not os.path.exists(before_path):
            print(f"{view:<10} {'new':<10} {'-':>8}  no baseline image")
            continue
        before = Image.open(before_path).convert("L")
        after = Image.open(os.path.join(args.after, name)).convert("L")
        if before.size != after.size:
            changed += 1
            print(f"{view:<10} {'resized':<10} {'-':>8}  {before.size} -> {after.size}")
            continue
        mask = ImageChops.difference(before, after).point(lambda v: 255 if v else 0)
        box = mask.getbbox()
        pixels = sum(mask.histogram()[255:])
        if not box:
            print(f"{view:<10} {'identical':<10} {0:>8}")
            continue
        changed += 1
        print(f"{view:<10} {'changed':<10} {pixels:>8}  ({box[0]},{box[1]})-({box[2]},{box[3]})")
        # Before | after | after faded with changed pixels in red.
        width, height = after.size
        highlight = Image.merge("RGB", [after.point(lambda v: 160 + v * 95 // 255)] * 3)
        highlight.paste((230, 0, 0), mask=mask.convert("1"))
        sheet = Image.new("RGB", (width * 3 + 20, height), "white")
        sheet.paste(before.convert("RGB"), (0, 0))
        sheet.paste(after.convert("RGB"), (width + 10, 0))
        sheet.paste(highlight, (2 * width + 20, 0))
        path = os.path.join(args.out, name)
        sheet.save(path)
        print(f"{'':<10} {'':<10} {'':>8}  {os.path.relpath(path, ROOT)}")
    for name in sorted(os.listdir(args.before)):
        if name.lower().endswith(".png") and name not in names:
            print(f"{os.path.splitext(name)[0]:<10} {'missing':<10} {'-':>8}  not captured this time")
    print(f"emulator: {changed} of {len(names)} view(s) differ from the baseline")


def run(args):
    qemu, mkflash = eink_qemu(args.eink_qemu)
    flash = package(mkflash)
    print("emulator: arrows/Enter/Backspace navigate, P is Power; close the window to stop.")
    subprocess.run(qemu_args(qemu, flash, args, False))


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = parser.add_subparsers(dest="command", required=True)
    for name in ("capture", "run"):
        p = sub.add_parser(name)
        p.add_argument("--eink-qemu", help="eink-qemu checkout (default: $EINK_QEMU)")
        p.add_argument("--offline", action="store_true", help="no network: shows error states")
        p.add_argument("--battery", type=int, help="fuel gauge charge in percent")
        if name == "capture":
            p.add_argument("views", nargs="*", help="views to capture, or all")
            p.add_argument("--out", default=os.path.join(ROOT, ".cache", "screens"))
            p.add_argument("--timeout", type=int, default=240,
                           help="seconds to wait for the first refresh")
            p.add_argument("--clockwise", action="store_true",
                           help="the build uses X3_ROTATE_CLOCKWISE=1")
    p = sub.add_parser("diff", help="compare two folders of captures")
    p.add_argument("before")
    p.add_argument("after")
    p.add_argument("--out", default=os.path.join(ROOT, ".cache", "screens", "diff"))
    args = parser.parse_args()
    {"capture": capture, "run": run, "diff": diff}[args.command](args)


if __name__ == "__main__":
    main()
