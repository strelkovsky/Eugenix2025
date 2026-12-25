"""Verify resource flow, frame selection and graph navigation on recorded Vulkan commands."""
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


def capture(exe, sample, expected, *options):
    result = subprocess.run([exe, sample, "--graph", "--frames", "10", *options],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
    log = result.stdout.decode(errors="replace")
    check(result.returncode == 0, log[-3000:])
    verify(log)
    row = re.search(r"Render graph: frame=0 passes=\d+ nodes=\d+ edges=\d+ omitted=0", log)
    check(row and all(edge in log for edge in expected), log[-3000:])
    print(sample, row[0], flush=True)


def follow(window, shortcut, wait_for, output):
    shortcut(ord("N"))
    wait_for(lambda: "Graph edge 1 -> 2 via Texture 0" in output())
    shortcut(0x23)
    frozen = wait_for(lambda: re.search(r"GPU history frozen frame=(\d+)", output()))
    shortcut(0x0d)
    wait_for(lambda: f"GPU draws selected: frame={frozen[1]} command=2" in output())
    shortcut(ord("J"))
    shortcut(ord("N"))
    shortcut(ord("N"))
    wait_for(lambda: output().count("Render graph:") >= 2)
    shortcut(ord("O"))
    wait_for(lambda: "GPU history: Scene color" in output())
    check(user32.SetWindowPos(window, None, 0, 0, 890, 650, 0x16), "Resize failed")
    wait_for(lambda: output().count("Render graph:") >= 3)
    print("Graph freeze, command, reopen, history and resize passed", flush=True)


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="Render graph ") as directory:
        os.environ["EUGENIX_VK_PIPELINE_CACHE_DIR"] = directory
        result = subprocess.run([exe, "5", "--no-ui", "--graph", "--frames", "2"], timeout=10)
        check(result.returncode == 2, "--graph requires UI")
        capture(exe, "5", ["Graph edge 0 -> 1"], "--frames-in-flight", "1")
        capture(exe, "21", ["Graph edge 0 -> 1 via Multipurpose 2 (2)"], "--frames-in-flight", "2")
        capture(exe, "43", ["Graph edge 1 -> 2 via G-Buffer UV (4)", "Graph edge 2 -> 3 via Scene color"],
                "--history", "--draws", "--timeline")
        capture(exe, "76", ["Graph edge 1 -> 2 via Texture 0", "Graph edge 3 -> 4 via Swapchain"],
                "--inspect", "Texture 0")
        exercise_window(exe, Path(directory) / "graph.log", "76", follow)
