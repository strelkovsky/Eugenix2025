"""Check free navigation, bookmark round trips and fixed measurements on a private pose."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroWindowTest import run_window


def check(exe, folder):
    bookmark = folder / "bistro.camera"
    env = dict(os.environ, EUGENIX_BISTRO_CAMERA="tour", EUGENIX_BISTRO_CAMERA_DIR=str(folder),
               EUGENIX_BISTRO_HOT_RELOAD="off", EUGENIX_BISTRO_GEOMETRY_CACHE="on",
               EUGENIX_BISTRO_TEXTURES="full", EUGENIX_BISTRO_SUBMISSION="taskshader",
               EUGENIX_BISTRO_SHADOWS="pcf", EUGENIX_BISTRO_SHADING="compute")

    def navigate(data, wait, press):
        if "Bistro camera run | tour" not in data:
            raise RuntimeError("Expected the standard tour")
        press(4)
        wait("camera preview | free")
        press("P")
        wait("camera preview | saved")
        before = bookmark.read_bytes()
        press("W", .3)
        press("P")
        wait("camera preview | saved", 2)
        moved = bookmark.read_bytes()
        if before == moved:
            raise RuntimeError("W did not move the camera")

        # A failed load must leave the live view intact.
        bookmark.write_text("BistroCamera 1\n1 2 3 0 90\n")
        press("L")
        wait("camera preview | missing or invalid bookmark")
        press("P")
        wait("camera preview | saved", 3)
        if bookmark.read_bytes() != moved:
            raise RuntimeError("Bad bookmark changed camera")
        press(4)
        wait("camera preview | tour")
        press("L")
        wait("camera preview | loaded")
        press(2)
        press("W", .25)
        wait(" | 600 frames ", 2)
        press("P")
        wait("camera preview | saved", 4)
        if bookmark.read_bytes() != moved:
            raise RuntimeError("Camera moved during the fixed run")
        press(4)
        wait("camera preview | tour", 2)
        press(2)
        wait(" | 600 frames ", 3)

    data = run_window(exe, folder, env, navigate)
    pose = "Bistro camera run | fixed | " + bookmark.read_text().splitlines()[1]
    if data.count(pose) != 1 or data.count("Bistro camera run | tour") != 2:
        raise RuntimeError("Expected tour, fixed and tour measurements")

    env["EUGENIX_BISTRO_CAMERA"] = "saved"
    cmd = [exe, "81", "--frames-in-flight", "1", "--frames", "664"]

    def launch():
        return subprocess.run(cmd, env=env, text=True, errors="replace", timeout=90,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT)

    app = launch()
    if (app.returncode or pose not in app.stdout or " | 600 frames " not in app.stdout or
            any(s in app.stdout for s in ("VUID-", "SYNC-HAZARD", "[Error]", "ERROR VALIDATION"))):
        raise RuntimeError(app.stdout[-4000:])
    bookmark.write_text("BistroCamera 1\n1 2 3 0 0 extra\n")
    app = launch()
    if not app.returncode or "missing or invalid bookmark" not in app.stdout:
        raise RuntimeError("Invalid saved view silently accepted")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro camera ") as temp:
        check(sys.argv[1], Path(temp))
