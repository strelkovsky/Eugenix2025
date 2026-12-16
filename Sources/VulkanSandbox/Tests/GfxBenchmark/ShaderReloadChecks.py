"""Exercise hot reload in one running Bistro instance, using a private copy of the GLSL."""

from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile
import time

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from LegacyWindowTest import find_window, user32


def exercise(exe, folder):
    source = folder / "GLSL copy"
    shutil.copytree(Path(__file__).resolve().parents[2] / "Shaders/GfxBenchmark", source)
    aa = source / "BistroAA.frag"
    history = source / "BistroShadowHistory.glsl"
    ray = source / "BistroRay.comp"
    original = aa.read_text()
    log = folder / "bistro.log"
    env = dict(os.environ, EUGENIX_BISTRO_HOT_RELOAD="off", EUGENIX_BISTRO_SHADER_DIR=str(source),
               EUGENIX_BISTRO_SHADOWS="checkerboard", EUGENIX_BISTRO_SHADING="compute",
               EUGENIX_BISTRO_TEXTURES="full", EUGENIX_BISTRO_GEOMETRY_CACHE="on")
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

        def press(number):
            scan = (0x3a + number) << 16
            key = 0x6f + number
            if not user32.PostMessageW(window, 0x100, key, scan + 1):
                raise RuntimeError("Key down failed")
            time.sleep(.1)
            user32.PostMessageW(window, 0x101, key, scan + 0xc0000001)

        try:
            data = wait(" | 600 frames ")
            window = find_window(app.pid)
            if not window:
                raise RuntimeError("Bistro window not found")
            if "Bistro ray queries unavailable" in data:
                sys.exit(77)
            press(5)
            wait("applied 0 stages | 0 pipelines")
            # A good fragment edit must not leak through a bad compute shader.
            aa.write_text(original.replace(".045", ".047"))
            good = ray.read_text()
            ray.write_text(good + "\n#error broken_batch\n")
            press(5)
            wait("broken_batch")
            ray.write_text(good)
            aa.write_text(original.replace("binding = 5", "binding = 6"))
            press(5)
            wait("shader interface changed")
            aa.write_text(original.replace(".045", ".047"))
            history.write_text(history.read_text().replace("62.0", "61.0"))
            shadow = source / "BistroShadow.frag"
            shadow.write_text(shadow.read_text().replace(".38", ".39"))
            press(5)
            wait("applied 4 stages | 4 pipelines")
            wait(" | 600 frames ", 2)
            press(6)
            wait("applied 0 stages | 0 pipelines", 2)
            ray.write_text(good.replace(".38", ".36"))
            wait("applied 4 stages | 1 pipeline")
            wait(" | 600 frames ", 3)
        finally:
            if app.poll() is None:
                handle = find_window(app.pid)
                if handle:
                    user32.PostMessageW(handle, 0x10, 0, 0)
            app.wait(timeout=45)

    data = log.read_text(errors="replace")
    if (app.returncode or data.count("previous shaders kept") != 2 or data.count("Bistro geometry cache") != 1
            or data.count(" | 600 frames ") != 3 or
            any(s in data for s in ("VUID-", "SYNC-HAZARD", "[Error]", "ERROR VALIDATION"))):
        raise RuntimeError(data[-4000:])


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro reload ") as directory:
        exercise(sys.argv[1], Path(directory))
