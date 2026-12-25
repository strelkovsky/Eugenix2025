"""Verify live resource intervals, the shared cursor and lifetime inspector navigation."""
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


def capture(exe, sample, name, *options):
    result = subprocess.run([exe, sample, "--lifetimes", "--frames", "10", *options],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
    log = result.stdout.decode(errors="replace")
    check(result.returncode == 0, log[-3000:])
    verify(log)
    row = re.search(r"GPU lifetime: frame=8 nodes=(\d+) catalog=(\d+) peak=(\d+) eligible=(\d+) "
                    r"groups=(\d+) savings=(\d+) untracked=\d+ omitted=0", log)
    check(row and 0 < int(row[3]) <= int(row[2]) and int(row[6]) <= int(row[4]), log[-3000:])
    check(f"Lifetime {name} nodes=" in log, log[-3000:])
    if sample == "43":
        check(int(row[4]) and "Lifetime G-Buffer albedo nodes=1..2" in log, log[-3000:])
    print(sample, row[0], flush=True)


def follow(window, shortcut, wait_for, output):
    shortcut(ord("L"))
    wait_for(lambda: "GPU lifetime:" in output())
    shortcut(0x23)
    frozen = wait_for(lambda: re.search(r"GPU history frozen frame=(\d+)", output()))
    shortcut(0x0d)
    wait_for(lambda: f"Render graph: frame={frozen[1]} " in output())
    shortcut(ord("N"))
    shortcut(ord("O"))
    wait_for(lambda: f"frame={frozen[1]} allocation=" in output())
    shortcut(ord("H"))
    before = output().count("GPU lifetime:")
    shortcut(ord("L"))
    shortcut(ord("L"))
    wait_for(lambda: output().count("GPU lifetime:") > before)
    check(user32.SetWindowPos(window, None, 0, 0, 890, 650, 0x16), "Resize failed")
    wait_for(lambda: output().count("GPU lifetime:") > before + 1)
    print("Freeze, graph, resource history, close/reopen and resize passed", flush=True)


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="Lifetime inspector ") as directory:
        os.environ["EUGENIX_VK_PIPELINE_CACHE_DIR"] = directory
        result = subprocess.run([exe, "5", "--no-ui", "--lifetimes", "--frames", "2"], timeout=10)
        check(result.returncode == 2, "--lifetimes requires UI")
        capture(exe, "21", "Multipurpose 3", "--frames-in-flight", "2", "--inspect", "Multipurpose 3")
        capture(exe, "43", "G-Buffer albedo", "--frames-in-flight", "1", "--history", "--graph", "--sync")
        capture(exe, "76", "Texture 0", "--inspect", "Texture 0")
        exercise_window(exe, Path(directory) / "lifetimes.log", "76", follow)
