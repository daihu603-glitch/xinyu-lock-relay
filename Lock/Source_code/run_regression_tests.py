import os
from pathlib import Path
import subprocess
import sys

SOURCE = Path(__file__).resolve().parent
ESP = SOURCE / "ESP32-S3"
HOST = ESP / "tests" / "host"
BUILD = HOST / ".build"
BUILD.mkdir(exist_ok=True)
CC = os.environ.get("CC", "gcc")
INCLUDES = [f"-I{HOST / 'include'}", f"-I{ESP / 'main' / 'inc'}"]
COMMON = ["-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", *INCLUDES]


def run(command):
    subprocess.run([str(part) for part in command], check=True)


run([CC, *COMMON, HOST / "test_fm225.c", ESP / "main" / "src" / "fm225.c",
     "-o", BUILD / "test_fm225.exe"])
run([BUILD / "test_fm225.exe"])
run([CC, *COMMON, HOST / "test_app_fsm.c", "-o", BUILD / "test_app_fsm.exe"])
run([BUILD / "test_app_fsm.exe"])
run([CC, *COMMON, "-Wno-unused-function", "-Wno-sign-compare", "-Wno-address",
     "-ffunction-sections", "-fdata-sections", HOST / "test_cloud_notifications.c",
     HOST / "cloud_stubs.c", "-Wl,--gc-sections", "-o", BUILD / "test_cloud_notifications.exe"])
run([BUILD / "test_cloud_notifications.exe"])
run([sys.executable, "-m", "unittest", "discover", "-s", SOURCE / "Remote" / "tests", "-v"])
print("All host and relay regression tests passed.")
