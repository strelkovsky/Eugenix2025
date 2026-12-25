"""Verify captured resource usage and navigation on real Vulkan commands."""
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


def capture(exe, sample, resource, usage, *options):
    result = subprocess.run([exe, sample, "--history", "--inspect", resource, "--frames", "10", *options],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
    log = result.stdout.decode(errors="replace")
    check(result.returncode == 0, log[-3000:])
    verify(log)
    row = re.search("GPU history: " + re.escape(resource) + r" frame=0 allocation=[1-9]\d* " + usage +
                    r" global=\d+ omitted=0", log)
    check(row, log[-3000:])
    print(sample, row[0], flush=True)


def follow(window, shortcut, wait_for, output):
    shortcut(ord("H"))
    wait_for(lambda: "GPU history: Vertex geometry" in output())
    shortcut(0x23)
    frozen = wait_for(lambda: re.search(r"GPU history frozen frame=(\d+)", output()))
    shortcut(0x23)
    wait_for(lambda: f"GPU history live frame={frozen[1]}" in output())
    shortcut(0x23)
    frozen = wait_for(lambda: re.search(r"GPU history live frame=\d+.*?GPU history frozen frame=(\d+)", output(), re.S))
    shortcut(0x0d)
    wait_for(lambda: f"GPU draws selected: frame={frozen[1]} command=1" in output())
    shortcut(ord("J"))
    shortcut(ord("H"))
    shortcut(ord("H"))
    wait_for(lambda: output().count("GPU history:") >= 2)
    shortcut(ord("O"))
    wait_for(lambda: "GPU inspector: Vertex geometry" in output())
    check(user32.SetWindowPos(window, None, 0, 0, 890, 650, 0x16), "Resize failed")
    wait_for(lambda: output().count("GPU history:") >= 3)
    print("Freeze, command snapshot, reopen, live resource and resize passed", flush=True)


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="Resource history ") as directory:
        os.environ["EUGENIX_VK_PIPELINE_CACHE_DIR"] = directory
        result = subprocess.run([exe, "5", "--no-ui", "--history", "--frames", "2"], timeout=10)
        check(result.returncode == 2, "--history requires UI")
        capture(exe, "5", "Wood", r"reads=1 writes=1 storage=0 barriers=2", "--frames-in-flight", "1")
        # Two frame buffers precede the source and copy. Both are consumed as two vertex streams.
        capture(exe, "21", "Multipurpose 2", r"reads=3 writes=1 storage=0 barriers=0", "--frames-in-flight", "2")
        capture(exe, "21", "Multipurpose 3", r"reads=2 writes=1 storage=0 barriers=0", "--frames-in-flight", "2")
        capture(exe, "43", "G-Buffer albedo", r"reads=[1-9]\d* writes=[1-9]\d* storage=0 barriers=[1-9]\d*",
                "--draws", "--timeline", "--buffers")
        capture(exe, "76", "Texture 0", r"reads=1 writes=1 storage=0 barriers=2")
        exercise_window(exe, Path(directory) / "history.log", "2", follow)
