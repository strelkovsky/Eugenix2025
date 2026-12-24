"""Inspect real Vulkan samples, including a resize while a preview is active."""
from pathlib import Path
import os
import re
import subprocess
import sys
import tempfile
import time

sys.dont_write_bytecode = True
from LegacyWindowTest import find_window, user32


def check(ok, message):
    if not ok:
        raise RuntimeError(message)


def verify(log):
    check(not re.search(r"ERROR VALIDATION|VUID-|SYNC-HAZARD|GPU inspector skipped", log), log[-3500:])


def run(exe, root, sample, resource, expected, *args):
    shot = root / f"{sample}.png"
    result = subprocess.run([exe, sample, "--inspect", resource, *args, "--frames", "12",
                             "--screenshot", shot, "--shot-frame", "10"],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
    log = result.stdout.decode(errors="replace")
    check(result.returncode == 0 and f"GPU inspector: {resource} {expected}" in log, log[-3000:])
    verify(log)
    check(shot.read_bytes()[-8:-4] == b"IEND", "Incomplete capture")
    if resource == "G-Buffer depth":
        bounds = re.search(r"GPU inspector range: (\S+) (\S+)", log)
        check(bounds and 0 <= float(bounds[1]) < float(bounds[2]) <= 1, "Invalid depth range")
    print(sample, resource, expected, flush=True)


def resize(exe, root):
    output = root / "window.log"
    with output.open("wb") as stream:
        app = subprocess.Popen([exe, "43"], stdout=stream, stderr=subprocess.STDOUT)

        def wait_for(probe):
            deadline = time.monotonic() + 18
            while app.poll() is None and time.monotonic() < deadline:
                if value := probe():
                    return value
                time.sleep(.04)
            raise RuntimeError("Inspector timeout\n" + output.read_text(errors="replace")[-3000:])

        def toggle():
            for code, down in [(0x11, True), (0x72, True), (0x72, False), (0x11, False)]:
                flags = (user32.MapVirtualKeyW(code, 0) << 16) | 1
                if not down:
                    flags |= 0xc0000000
                check(user32.PostMessageW(window, 0x100 if down else 0x101, code, flags), "Key event failed")
                time.sleep(.09)

        def frames():
            return re.findall(r"GPU inspector: G-Buffer albedo .*preview=(\d+x\d+)",
                              output.read_text(errors="replace"))

        try:
            window = wait_for(lambda: find_window(app.pid))
            time.sleep(1)
            toggle()
            first = wait_for(frames)[0]
            check(user32.SetWindowPos(window, None, 0, 0, 876, 530, 0x16), "Resize failed")
            wait_for(lambda: len(frames()) >= 2 and frames()[-1] != first)
            print("Ctrl+F3 and resize", first, frames()[-1], flush=True)
            toggle()
            time.sleep(.25)
            count = len(frames())
            toggle()
            wait_for(lambda: len(frames()) > count)
            print("Reopened after retiring the previous preview", flush=True)
        finally:
            if app.poll() is None:
                handle = find_window(app.pid)
                if handle:
                    user32.PostMessageW(handle, 0x10, 0, 0)
                app.wait(timeout=15)
    check(app.returncode == 0, "Sample did not shut down cleanly")
    verify(output.read_text(errors="replace"))


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="GPU inspector ") as directory:
        root = Path(directory)
        os.environ["EUGENIX_VK_PIPELINE_CACHE_DIR"] = str(root)
        run(exe, root, "2", "Vertex geometry", "mip=0 layer=0 offset=0 bytes=60 preview=0x0",
            "--frames-in-flight", "1")
        run(exe, root, "5", "Wood", "mip=0 layer=0 offset=0 bytes=0 preview=500x500")
        run(exe, root, "36", "IBL specular", "mip=2 layer=4 offset=0 bytes=0 preview=32x32",
            "--inspect-mip", "2", "--inspect-layer", "4")
        run(exe, root, "53", "G-Buffer depth", "mip=0 layer=0 offset=0 bytes=0 preview=640x480")
        resize(exe, root)
