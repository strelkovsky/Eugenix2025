"""Run one original Windows sample under the Vulkan validation and screenshot layers."""

import ctypes as ct
from ctypes import wintypes as win
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time


user32 = ct.WinDLL("user32", use_last_error=True)
WindowCallback = ct.WINFUNCTYPE(win.BOOL, win.HWND, win.LPARAM)
user32.EnumWindows.argtypes = (WindowCallback, win.LPARAM)
user32.GetWindowThreadProcessId.argtypes = (win.HWND, ct.POINTER(win.DWORD))
user32.GetClassNameW.argtypes = (win.HWND, win.LPWSTR, ct.c_int)
user32.SetWindowPos.argtypes = (win.HWND, win.HWND, ct.c_int, ct.c_int, ct.c_int, ct.c_int, win.UINT)
user32.ShowWindowAsync.argtypes = (win.HWND, ct.c_int)
user32.IsWindowVisible.argtypes = (win.HWND,)
user32.IsIconic.argtypes = (win.HWND,)
user32.PostMessageW.argtypes = (win.HWND, win.UINT, win.WPARAM, win.LPARAM)


def find_window(pid):
    windows = []

    @WindowCallback
    def visit(hwnd, _):
        owner = win.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ct.byref(owner))
        if owner.value == pid and user32.IsWindowVisible(hwnd):
            name = ct.create_unicode_buffer(256)
            user32.GetClassNameW(hwnd, name, len(name))
            if name.value.startswith("GLFW"):
                windows.append(hwnd)
                return False
        return True

    user32.EnumWindows(visit, 0)
    return windows[0] if windows else None


def image_size(path):
    # The screenshot layer writes P6 asynchronously. Only count a complete frame.
    try:
        with path.open("rb") as stream:
            header = stream.read(80).split(None, 4)
            if len(header) < 4 or header[0] != b"P6" or header[3] != b"255":
                return None
            width, height = int(header[1]), int(header[2])
            if path.stat().st_size >= 3 * width * height:
                return width, height
    except (OSError, ValueError):
        return None


def exercise(app, sample, folder):
    frames = (2, 100, 300, 600, 1200, 2400)
    env = dict(os.environ, VK_LAYER_VALIDATE_SYNC="1",
               VK_INSTANCE_LAYERS="VK_LAYER_KHRONOS_validation;VK_LAYER_LUNARG_screenshot",
               VK_SCREENSHOT_FRAMES=",".join(map(str, frames)), VK_SCREENSHOT_DIR=str(folder) + os.sep)
    process = subprocess.Popen([app, sample], env=env)

    def wait_for(probe, description, timeout=12):
        deadline = time.monotonic() + timeout
        while process.poll() is None and time.monotonic() < deadline:
            value = probe()
            if value:
                return value
            time.sleep(0.005)
        raise RuntimeError(f"Sample {sample} did not reach {description}, exit code {process.poll()}")

    try:
        hwnd = wait_for(lambda: find_window(process.pid), "window creation")
        wait_for(lambda: (folder / "2.ppm").exists(), "first capture")
        # SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE
        if not user32.SetWindowPos(hwnd, None, 0, 0, 816, 548, 0x16):
            raise ct.WinError(ct.get_last_error())

        original = wait_for(lambda: image_size(folder / "2.ppm"), "completed first capture")

        def resized():
            for frame in frames[1:]:
                size = image_size(folder / f"{frame}.ppm")
                if size and size != original:
                    return size

        changed = wait_for(resized, "presentation after resize")
        print(f"Sample {sample} resized from {original} to {changed}")
        user32.ShowWindowAsync(hwnd, 6)  # SW_MINIMIZE
        wait_for(lambda: user32.IsIconic(hwnd), "minimization")
        # Let the render loop enter its zero-extent wait before requesting close.
        time.sleep(0.2)
        if not user32.PostMessageW(hwnd, 0x0010, 0, 0):  # WM_CLOSE
            raise ct.WinError(ct.get_last_error())
        if process.wait(timeout=5) != 0:
            raise RuntimeError(f"Sample {sample} failed on close")
    finally:
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=3)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="VulkanSandbox-", dir=Path.cwd()) as directory:
        exercise(sys.argv[1], sys.argv[2], Path(directory))
