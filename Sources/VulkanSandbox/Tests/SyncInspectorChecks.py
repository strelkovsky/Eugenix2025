"""Inspect real synchronization scopes without injecting invalid Vulkan commands."""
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


def capture(exe, sample, expected, *options, pairs=False):
    mode = "--sync-pairs" if pairs else "--sync"
    result = subprocess.run([exe, sample, mode, "--frames", "10", *options],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
    log = result.stdout.decode(errors="replace")
    check(result.returncode == 0, log[-3000:])
    verify(log)
    row = re.search(r"GPU sync: frame=0 images=(\d+) global=(\d+) wide=(\d+) repeated=\d+ pairs=(\d+) "
                    r"review=\d+ unknown=\d+ omitted=0 limited=0", log)
    check(row and int(row[1]) and int(row[3]) and int(row[4]), log[-3000:])
    check(int(row[2]) or sample == "43", log[-3000:])
    check(expected in log, log[-3000:])
    print(sample, row[0], flush=True)


def follow(window, shortcut, wait_for, output):
    shortcut(ord("Y"))
    wait_for(lambda: "Sync pair RAW Texture 0 1 -> 2 Direct" in output())
    shortcut(0x23)
    frozen = wait_for(lambda: re.search(r"GPU history frozen frame=(\d+)", output()))
    shortcut(0x0d)
    wait_for(lambda: f"Render graph: frame={frozen[1]} " in output())
    shortcut(ord("N"))
    shortcut(ord("O"))
    wait_for(lambda: f"GPU history: Texture 0 frame={frozen[1]} " in output())
    shortcut(ord("Y"))
    shortcut(ord("Y"))
    wait_for(lambda: output().count("GPU sync:") >= 2)
    check(user32.SetWindowPos(window, None, 0, 0, 890, 650, 0x16), "Resize failed")
    wait_for(lambda: output().count("GPU sync:") >= 3)
    print("Freeze, graph, resource history, close/reopen and resize passed", flush=True)


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="Sync inspector ") as directory:
        os.environ["EUGENIX_VK_PIPELINE_CACHE_DIR"] = directory
        result = subprocess.run([exe, "5", "--no-ui", "--sync", "--frames", "2"], timeout=10)
        check(result.returncode == 2, "--sync requires UI")
        capture(exe, "5", "Sync pair RAW Wood 0 -> 1 Direct", "--frames-in-flight", "1")
        capture(exe, "21", "Sync pair RAW Multipurpose 3 0 -> 1 Direct", "--frames-in-flight", "2",
                "--inspect", "Multipurpose 3")
        capture(exe, "43", "Sync pair RAW G-Buffer albedo 1 -> 2 Direct", "--inspect", "G-Buffer albedo", pairs=True)
        capture(exe, "76", "Sync pair RAW Texture 0 1 -> 2 Direct", "--history", "--graph", "--timeline")
        exercise_window(exe, Path(directory) / "sync.log", "76", follow)
