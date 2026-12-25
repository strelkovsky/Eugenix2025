"""Verify asynchronous geometry readback, draw links and resizing during inspection."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from LegacyWindowTest import user32
from ResourceInspectorChecks import check, verify
from DrawInspectorChecks import exercise_window


def capture(exe, sample, pattern, *options):
    result = subprocess.run([exe, sample, "--buffers", "--frames", "12", *options],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
    log = result.stdout.decode(errors="replace")
    check(result.returncode == 0, log[-3000:])
    verify(log)
    row = re.search("GPU buffer: " + pattern, log)
    check(row, log[-3000:])
    print(sample, row[0], flush=True)


def follow(window, shortcut, wait_for, output):
    shortcut(ord("J"))
    wait_for(lambda: "DrawIndexedIndirect pipeline=" in output())
    shortcut(ord("G"))
    ready = "GPU buffer: IndirectRendering.frag streams=3 draws=100 primitives=12"
    wait_for(lambda: ready in output())
    check(user32.SetWindowPos(window, None, 0, 0, 890, 650, 0x16), "Resize failed")
    wait_for(lambda: output().count(ready) >= 2)
    shortcut(ord("G"))
    shortcut(ord("G"))
    wait_for(lambda: output().count(ready) >= 3)
    print("Inspect draw, resize, close and reopen passed", flush=True)


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="Buffer viewer ") as directory:
        os.environ["EUGENIX_VK_PIPELINE_CACHE_DIR"] = directory
        result = subprocess.run([exe, "5", "--no-ui", "--buffers", "--frames", "2"], timeout=10)
        check(result.returncode == 2, "--buffers requires UI")
        capture(exe, "2", r"main.frag streams=1 draws=1 primitives=1 ")
        capture(exe, "5", r"main_ubo_textured.frag streams=2 draws=1 primitives=2 ", "--frames-in-flight", "1")
        capture(exe, "43", r"SceneDeferred.frag streams=2 draws=1 primitives=12 ", "--draws", "--timeline")
        capture(exe, "63", r"IndirectRendering.frag streams=3 draws=100 primitives=12 ")
        capture(exe, "76", r".+ streams=1 draws=1 primitives=0 ")
        exercise_window(exe, Path(directory) / "viewer.log", "63", follow)
