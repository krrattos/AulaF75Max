"""Check plugin loading and frame encoding without sending keyboard commands."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--openrgb", default="openrgb", help="OpenRGB executable")
args = parser.parse_args()
root = Path(__file__).resolve().parent
plugin = root / "AulaF75Max.so"
if not plugin.is_file():
    raise SystemExit("Build AulaF75Max.so with make first.")
# Avoid interacting with a pre-existing OpenRGB GUI or server.
if subprocess.run(["pgrep", "-ix", "openrgb"], stdout=subprocess.DEVNULL).returncode == 0:
    raise SystemExit("Exit OpenRGB completely (including its tray/server) before this test.")
with tempfile.TemporaryDirectory(prefix="f75max-mock-") as directory:
    test = Path(directory)
    plugins = test / "plugins"
    plugins.mkdir()
    shutil.copy2(plugin, plugins / plugin.name)
    (test / "OpenRGB.json").write_text(json.dumps({
        "Plugins": {"plugins": [{"name": "AULA F75 Max", "enabled": True}]}
    }))
    output = test / "frame.bin"
    env = dict(os.environ, F75MAX_MOCK="1", F75MAX_MOCK_OUTPUT=str(output),
               QT_DEBUG_PLUGINS="1")
    command = [args.openrgb, "--config", str(test), "--nodetect", "--noautoconnect",
               "--loglevel", "6", "--gui", "--startminimized"]
    logfile = test / "console.txt"
    with logfile.open("wb") as console:
        p = subprocess.Popen(command, env=env, stdout=console, stderr=console)
        try:
            deadline = time.monotonic() + 25
            while time.monotonic() < deadline:
                if p.poll() is not None:
                    raise RuntimeError(f"OpenRGB exited with code {p.returncode}")
                if output.exists():
                    raw = output.read_bytes()
                    if len(raw) == 390 and all(raw[i] == 0 for i in range(0, len(raw), 65)):
                        frame = b"".join(raw[i+1:i+65] for i in range(0, len(raw), 65))
                        if frame[:4] == bytes((1, 255, 0, 0)) and frame[324:328] == bytes((102, 0, 255, 0)):
                            print("PASS: OpenRGB loaded the Linux plugin and encoded Esc red and Right Arrow green.")
                            break
                time.sleep(0.25)
            else:
                raise RuntimeError("No valid mock frame received within 25 seconds.")
        except Exception as exc:
            print("FAIL:", exc)
            print(logfile.read_text(errors="replace")[-12000:])
            raise SystemExit(1)
        finally:
            if p.poll() is None:
                p.terminate()
                try:
                    p.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    p.kill()
                    p.wait()
