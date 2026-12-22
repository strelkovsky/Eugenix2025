"""Exercise a running Bistro sample through its own GLFW window on Windows."""

from pathlib import Path
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from LegacyWindowTest import find_window, user32


def run_window(exe, folder, env, exercise):
    log = folder / "bistro.log"
    with log.open("wb") as stream:
        app = subprocess.Popen([exe, "81", "--frames-in-flight", "2", "--frames", "40000"],
                               env=env, stdout=stream, stderr=stream)

        def wait(message, count=1):
            end = time.monotonic() + 55
            while app.poll() is None and time.monotonic() < end:
                data = log.read_text(errors="replace")
                if data.count(message) >= count:
                    print(message, count, flush=True)
                    return data
                time.sleep(.04)
            raise RuntimeError(f"Waiting for {message}\n" + log.read_text(errors="replace")[-3500:])

        def press(button, duration=.1):
            # Integer arguments are function keys F1-F10. GLFW also needs a scan code.
            if isinstance(button, int):
                key, scan = 0x6f + button, 0x3a + button
            elif button == "PageDown":
                key, scan = 0x22, 0x151
            elif button == "PageUp":
                key, scan = 0x21, 0x149
            elif button in ("Home", "End"):
                key, scan = (0x24, 0x147) if button == "Home" else (0x23, 0x14f)
            elif button in ("Insert", "Delete"):
                # Extended scan codes distinguish the navigation block from the keypad.
                key, scan = (0x2d, 0x152) if button == "Insert" else (0x2e, 0x153)
            else:
                key = ord(button)
                scan = user32.MapVirtualKeyW(key, 0)
            if not scan or not user32.PostMessageW(window, 0x100, key, (scan << 16) | 1):
                raise RuntimeError(f"Key down failed for {button}")
            time.sleep(duration)
            if not user32.PostMessageW(window, 0x101, key, (scan << 16) | 0xc0000001):
                raise RuntimeError(f"Key up failed for {button}")

        try:
            data = wait(" | 600 frames ")
            window = find_window(app.pid)
            if not window:
                raise RuntimeError("Bistro window not found")
            exercise(data, wait, press)
        finally:
            if app.poll() is None:
                handle = find_window(app.pid)
                if handle:
                    user32.PostMessageW(handle, 0x10, 0, 0)
            app.wait(timeout=45)

    data = log.read_text(errors="replace")
    if app.returncode or any(s in data for s in ("VUID-", "SYNC-HAZARD", "[Error]", "ERROR VALIDATION")):
        raise RuntimeError(data[-4000:])
    return data
