from pathlib import Path
import subprocess

Import("env")

subprocess.run([env.subst("$PYTHONEXE"),
                str(Path(env.subst("$PROJECT_DIR")) / "tools" / "weather_codes.py")], check=True)
