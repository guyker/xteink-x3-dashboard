import os
from pathlib import Path
import shutil
import subprocess

Import("env")

root = Path(env.subst("$PROJECT_DIR"))
out = Path(env.subst("$BUILD_DIR")) / "profile"
python = shutil.which("python" if os.name == "nt" else "python3") or env.subst("$PYTHONEXE")
args = [python, str(root / "tools" / "device_profile.py"), "--out", str(out)]
device = env.subst("$PIOENV") == "x3-device"
if device:
    if os.environ.get("X3_DEVICE_PROFILE"):
        args += ["--profile", os.environ["X3_DEVICE_PROFILE"]]
    if os.environ.get("X3_DEVICE_WIFI"):
        args += ["--wifi", os.environ["X3_DEVICE_WIFI"]]
    elif os.environ.get("X3_DEVICE_ALLOW_OPEN_WIFI") != "1":
        raise RuntimeError("Device build requires a Wi-Fi file or explicit open Wi-Fi opt-in.")
if subprocess.run(args).returncode:
    raise RuntimeError("Device profile generation failed.")
env.Append(CPPPATH=[str(out)], CPPDEFINES=["X3_BUILD_PROFILE"])
if not device:
    env.Append(CPPDEFINES=["X3_EMULATOR_IMAGE"])
