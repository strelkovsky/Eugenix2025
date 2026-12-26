"""Trace real render and compute work and open a recorded output in the resource inspector."""
from pathlib import Path
import os
import re
import subprocess
import sys
import tempfile
import time

sys.dont_write_bytecode = True
from LegacyWindowTest import find_window, user32
from ResourceInspectorChecks import check, verify


def capture(exe, root, sample, expected, *args):
    image = root / f"{sample}.png"
    option = "--timeline" if sample == "76" else "--passes"
    result = subprocess.run([exe, sample, option, *args, "--frames", "12",
                             "--screenshot", image, "--shot-frame", "10"],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=35)
    log = result.stdout.decode(errors="replace")
    check(result.returncode == 0, log[-3000:])
    verify(log)
    rows = re.findall(r"  (Graphics|Compute) (.+?) \| (-?\d+\.\d+) ms \| (\d+) draws \| (\d+) links", log)
    check(len(rows) == len(expected), log[-3000:])
    for (kind, name, ms, draws, links), (stage, shader, calls, minimum) in zip(rows, expected):
        check(kind == stage and shader in name and int(draws) == calls and int(links) >= minimum, log[-3000:])
    times = [float(row[2]) for row in rows]
    check(all(value == -1 for value in times) or all(value >= 0 for value in times), "Partial timestamp results")
    if "GPU timing unavailable" not in log and any(value >= 0 for value in times):
        check(sum(times) > 0, "Empty GPU timings")
    check(image.read_bytes()[-8:-4] == b"IEND", "Incomplete capture")
    print(sample, rows, flush=True)


def follow_output(exe, root):
    log = root / "passes.log"
    with log.open("wb") as stream:
        app = subprocess.Popen([exe, "76"], stdout=stream, stderr=subprocess.STDOUT)

        def wait_for(probe):
            deadline = time.monotonic() + 15
            while app.poll() is None and time.monotonic() < deadline:
                if value := probe():
                    return value
                time.sleep(.04)
            raise RuntimeError("Pass inspector timeout\n" + log.read_text(errors="replace")[-3000:])

        def shortcut(code):
            for key, down in [(0x11, True), (code, True), (code, False), (0x11, False)]:
                flags = (user32.MapVirtualKeyW(key, 0) << 16) | 1
                if key in (0x21, 0x23, 0x2d):  # Extended Page Up, End and Insert.
                    flags |= 1 << 24
                if not down:
                    flags |= 0xc0000000
                check(user32.PostMessageW(window, 0x100 if down else 0x101, key, flags), "Key event failed")
                time.sleep(.1)

        try:
            window = wait_for(lambda: find_window(app.pid))
            time.sleep(1)
            shortcut(0x73)  # Ctrl+F4
            wait_for(lambda: "Compute ComputeImage_compute.comp" in log.read_text(errors="replace"))
            wait_for(lambda: "GPU timeline ready: 120 frames" in log.read_text(errors="replace"))
            shortcut(0x21)  # Ctrl+Page Up
            frozen = wait_for(lambda: re.search(r"GPU timeline frozen frame=(\d+) count=120 reference=auto",
                                                log.read_text(errors="replace")))
            shortcut(0x2d)  # Ctrl+Insert
            wait_for(lambda: f"frozen frame={frozen[1]} count=120 reference=pinned" in log.read_text(errors="replace"))
            shortcut(0x23)  # Ctrl+End
            wait_for(lambda: "GPU timeline live" in log.read_text(errors="replace"))
            shortcut(0x0d)  # Ctrl+Enter
            wait_for(lambda: "preview=513x377" in log.read_text(errors="replace"))
            check(user32.SetWindowPos(window, None, 0, 0, 890, 650, 0x16), "Resize failed")
            wait_for(lambda: log.read_text(errors="replace").count("GPU passes:") >= 2)
            wait_for(lambda: log.read_text(errors="replace").count("preview=513x377") >= 2)
            print("Ctrl+F4, compute output, Ctrl+Enter and resize passed", flush=True)
        finally:
            if app.poll() is None:
                handle = find_window(app.pid)
                if handle:
                    user32.PostMessageW(handle, 0x10, 0, 0)
                app.wait(timeout=15)
    check(app.returncode == 0, "Sample did not shut down cleanly")
    verify(log.read_text(errors="replace"))


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="Pass inspector ") as directory:
        root = Path(directory)
        os.environ["EUGENIX_VK_PIPELINE_CACHE_DIR"] = str(root)
        tail = [("Graphics", "lessonPresent.frag", 1, 1), ("Graphics", "ImGui", 0, 0)]
        capture(exe, root, "5", [("Graphics", "", 1, 4)], "--frames-in-flight", "1")
        capture(exe, root, "43", [("Graphics", "SceneDeferred.frag", 1, 6),
                                  ("Graphics", "DeferredShading_displayProgram.frag", 1, 5), *tail])
        capture(exe, root, "76", [("Compute", "ComputeImage_compute.comp", 0, 1),
                                  ("Graphics", "ComputeImage_screen.frag", 1, 2), *tail])
        # Forward scene with no benchmark assets, using the same shadow and PBR stages as Bistro.
        os.environ["EUGENIX_BISTRO"] = str(root / "absent")
        capture(exe, root, "83", [("Graphics", "BistroShadow.frag", 7, 7),
                                  ("Graphics", "BistroProbe.frag", 32, 7),
                                  ("Graphics", "BistroScenePresent.frag", 1, 1), tail[-1]],
                "--frames-in-flight", "2")
        follow_output(exe, root)
