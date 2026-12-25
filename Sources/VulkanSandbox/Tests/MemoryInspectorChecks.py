"""Check allocation history, resize comparison and teardown on actual Vulkan samples."""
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


def verify_shutdown(log):
    verify(log)
    summary = re.search(r"GPU memory shutdown: created=(\d+) freed=(\d+) live=0 bytes=0", log)
    check(summary and int(summary[1]) > 0 and summary[1] == summary[2], log[-3000:])
    print(summary[0], flush=True)


def history(exe, sample, *options):
    result = subprocess.run([exe, sample, "--memory", "--frames", "125", *options],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=35)
    log = result.stdout.decode(errors="replace")
    check(result.returncode == 0, log[-3000:])
    row = re.search(r"GPU memory sample: count=(\d+) bytes=(\d+) local=(\d+) peak=(\d+) "
                    r"images=(\d+) buffers=(\d+) AS=\d+ budget=(on|off) history=120", log)
    check(row, log[-3000:])
    count, size, local, peak, images, buffers = map(int, row.groups()[:6])
    check(peak >= size >= local > 0 and count >= images + buffers and images and buffers, row[0])
    if sample == "5":
        check(row[7] == "off", "Vulkan 1.0 budget fallback failed")
    print(sample, row[0], flush=True)
    verify_shutdown(log)


def compare(exe, path):
    with path.open("wb") as stream:
        app = subprocess.Popen([exe, "43"], stdout=stream, stderr=subprocess.STDOUT)

        def output():
            return path.read_text(errors="replace")

        def wait_for(probe):
            deadline = time.monotonic() + 15
            while app.poll() is None and time.monotonic() < deadline:
                if value := probe():
                    return value
                time.sleep(.05)
            raise RuntimeError("Memory inspector timeout\n" + output()[-3000:])

        def shortcut(letter):
            code = ord(letter)
            for key, down in [(0x11, True), (code, True), (code, False), (0x11, False)]:
                flags = (user32.MapVirtualKeyW(key, 0) << 16) | 1
                if not down:
                    flags |= 0xc0000000
                check(user32.PostMessageW(window, 0x100 if down else 0x101, key, flags), "Key event failed")
                time.sleep(.1)

        try:
            window = wait_for(lambda: find_window(app.pid))
            time.sleep(1)
            shortcut("M")
            wait_for(lambda: "history=120" in output())
            shortcut("B")
            wait_for(lambda: "GPU memory baseline:" in output())
            check(user32.SetWindowPos(window, None, 0, 0, 890, 650, 0x16), "Resize failed")
            time.sleep(1)
            shortcut("B")
            wait_for(lambda: output().count("GPU memory baseline:") == 2)
            before, after = re.findall(r"GPU memory baseline: count=\d+ bytes=(\d+)", output())
            delta = re.search(r"GPU memory comparison: new=(\d+) bytes=(\d+) freed=(\d+)", output())
            check(int(before) > int(after) and delta and all(int(n) > 0 for n in delta.groups()), output()[-3000:])
            print("Ctrl+M, Ctrl+B and resize", before, after, delta[0], flush=True)
        finally:
            if app.poll() is None:
                handle = find_window(app.pid)
                if handle:
                    user32.PostMessageW(handle, 0x10, 0, 0)
                app.wait(timeout=15)
    check(app.returncode == 0, output()[-3000:])
    verify_shutdown(output())


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="Memory inspector ") as directory:
        os.environ["EUGENIX_VK_PIPELINE_CACHE_DIR"] = directory
        invalid = subprocess.run([exe, "5", "--memory", "--no-ui", "--frames", "2"], timeout=10)
        check(invalid.returncode == 2, "--memory requires UI")
        history(exe, "5", "--frames-in-flight", "1")
        history(exe, "43", "--frames-in-flight", "2", "--inspect", "G-Buffer albedo")
        compare(exe, Path(directory) / "memory.log")
