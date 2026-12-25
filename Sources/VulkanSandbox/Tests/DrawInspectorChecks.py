"""Inspect real direct, indirect, instanced and compute commands and follow their links."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

sys.dont_write_bytecode = True
from LegacyWindowTest import find_window, user32
from ResourceInspectorChecks import check, verify


def capture(exe, sample, pattern, *options):
    result = subprocess.run([exe, sample, "--draws", "--frames", "10", *options],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
    log = result.stdout.decode(errors="replace")
    check(result.returncode == 0, log[-3000:])
    verify(log)
    check("omitted=0" in log and "pipeline=0 " not in log, log[-3000:])
    first = re.search("Command #1 pass=1 " + pattern, log)
    check(first, log[-3000:])
    print(sample, first[0], flush=True)


def follow(window, shortcut, wait_for, output):
    shortcut(ord("J"))
    wait_for(lambda: "commands=3 dispatches=1 indirect=0 omitted=0" in output())
    shortcut(0x23)  # Ctrl+End
    frozen = wait_for(lambda: re.search(r"GPU draws frozen frame=(\d+)", output()))
    shortcut(0x23)
    wait_for(lambda: f"GPU draws live frame={frozen[1]}" in output())
    shortcut(0x0d)
    wait_for(lambda: "GPU pipeline selected: #1 ComputeImage_compute.comp" in output())
    shortcut(ord("P"))
    shortcut(ord("J"))
    shortcut(ord("J"))
    wait_for(lambda: output().count("GPU draws:") >= 2)
    shortcut(ord("O"))
    wait_for(lambda: "preview=513x377" in output())
    check(user32.SetWindowPos(window, None, 0, 0, 890, 650, 0x16), "Resize failed")
    wait_for(lambda: output().count("GPU draws:") >= 3)
    wait_for(lambda: output().count("preview=513x377") >= 2)
    print("Ctrl+J, freeze/resume, pipeline, compute output and resize passed", flush=True)


def exercise_window(exe, path, sample, action):
    with path.open("wb") as stream:
        app = subprocess.Popen([exe, sample], stdout=stream, stderr=subprocess.STDOUT)

        def output():
            return path.read_text(errors="replace")

        def wait_for(probe):
            deadline = time.monotonic() + 15
            while app.poll() is None and time.monotonic() < deadline:
                if value := probe():
                    return value
                time.sleep(.05)
            raise RuntimeError("Draw inspector timeout\n" + output()[-3000:])

        def shortcut(code):
            for key, down in [(0x11, True), (code, True), (code, False), (0x11, False)]:
                flags = (user32.MapVirtualKeyW(key, 0) << 16) | 1
                if key == 0x23:
                    flags |= 1 << 24
                if not down:
                    flags |= 0xc0000000
                check(user32.PostMessageW(window, 0x100 if down else 0x101, key, flags), "Key event failed")
                time.sleep(.1)

        try:
            window = wait_for(lambda: find_window(app.pid))
            time.sleep(1)
            action(window, shortcut, wait_for, output)
        finally:
            if app.poll() is None:
                handle = find_window(app.pid)
                if handle:
                    user32.PostMessageW(handle, 0x10, 0, 0)
                app.wait(timeout=15)
    check(app.returncode == 0, output()[-3000:])
    verify(output())


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="Draw inspector ") as directory:
        os.environ["EUGENIX_VK_PIPELINE_CACHE_DIR"] = directory
        result = subprocess.run([exe, "5", "--no-ui", "--draws", "--frames", "2"], timeout=10)
        check(result.returncode == 2, "--draws requires UI")
        capture(exe, "5", r"DrawIndexed pipeline=1 shader=main_ubo_textured.frag count=6 instances=1 .*resources=4",
                "--frames-in-flight", "1")
        capture(exe, "43", r"DrawIndexed pipeline=1 shader=SceneDeferred.frag count=36 instances=4 .*targets=5",
                "--timeline")
        capture(exe, "63", r"DrawIndexedIndirect pipeline=1 shader=IndirectRendering.frag count=100 ")
        capture(exe, "76", r"Dispatch pipeline=1 shader=ComputeImage_compute.comp .*groups=65x48x1 resources=2")
        exercise_window(exe, Path(directory) / "draws.log", "76", follow)
