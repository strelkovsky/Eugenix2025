"""Exercise hot reload without modifying installed GLSL, SPIR-V or the user's source tree."""
from pathlib import Path
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

sys.dont_write_bytecode = True
from LegacyWindowTest import find_window, user32
from ReloadShaders import tool


def check(ok, message):
    if not ok:
        raise RuntimeError(message)


def exercise(exe, folder, source, sample, action, *, ui=False):
    log = folder / f"{sample}.log"
    env = dict(os.environ, EUGENIX_VK_SHADER_DIR=str(source), EUGENIX_VK_HOT_RELOAD="off")
    with log.open("wb") as stream:
        options = ["--memory", "--frames-in-flight", "2"] if ui else ["--no-ui"]
        app = subprocess.Popen([exe, sample, *options, "--capture-dir", folder],
                               env=env, stdout=stream, stderr=stream)

        def wait_for(probe):
            deadline = time.monotonic() + 30
            while app.poll() is None and time.monotonic() < deadline:
                if result := probe():
                    return result
                time.sleep(.05)
            raise RuntimeError(f"Sample {sample} timed out or exited\n" + log.read_text(errors="replace")[-3500:])

        def wait(message, count=1):
            wait_for(lambda: log.read_text(errors="replace").count(message) >= count)
            print(sample, message, count, flush=True)

        def key(code, down):
            flags = (user32.MapVirtualKeyW(code, 0) << 16) | 1
            if not down:
                flags |= 0xc0000000
            check(user32.PostMessageW(window, 0x100 if down else 0x101, code, flags), "Key event failed")
            time.sleep(.08)

        def press(code=0x74, ctrl=True):
            if ctrl:
                key(0x11, True)
            key(code, True)
            key(code, False)
            if ctrl:
                key(0x11, False)

        def screenshot():
            previous = set(folder.glob("*.png"))
            press(0x7b, True)
            path = next(iter(wait_for(lambda: set(folder.glob("*.png")) - previous)))

            def complete():
                try:
                    data = path.read_bytes()
                    return data if b"IEND" in data[-12:] else None
                except PermissionError:
                    return None

            return wait_for(complete)

        try:
            window = wait_for(lambda: find_window(app.pid))
            time.sleep(.8)
            press()
            wait("applied 0 stages | 0 pipelines")
            if action:
                action(wait, press, screenshot)
        finally:
            if app.poll() is None:
                handle = find_window(app.pid)
                if handle:
                    user32.PostMessageW(handle, 0x10, 0, 0)
                app.wait(timeout=20)
    text = log.read_text(errors="replace")
    check(app.returncode == 0 and not any(token in text for token in
          ("[Error]", "VUID-", "SYNC-HAZARD", "ERROR VALIDATION")), text[-3500:])
    if ui:
        lifetime = re.search(r"GPU lifetime \| submitted=(\d+) completed=(\d+) pending=(\d+) "
                             r"peak=(\d+) deferred=(\d+) released=(\d+)", text)
        check(lifetime, text[-3500:])
        submitted, completed, pending, peak, deferred, released = map(int, lifetime.groups())
        check(submitted == completed and submitted > 1 and pending == 0, lifetime[0])
        check(peak > 0 and deferred == released and released > 0, lifetime[0])
        print(sample, lifetime[0], flush=True)


def run(exe, shaders, root):
    source = root / "Vulkan shaders"
    for name in ("TriangleApp", "UBO", "Tutorials"):
        shutil.copytree(shaders / name, source / name, ignore=shutil.ignore_patterns("*.spv"))
    tutorials = source / "Tutorials"

    def triangle(wait, press, screenshot):
        frag = source / "TriangleApp/main.frag"
        original = frag.read_text()
        before = screenshot()
        include = frag.parent / "shared" / "tint.inc"
        include.parent.mkdir()
        include.write_text("#define TINT vec3(1,0,0)\n")
        frag.write_text(original.replace("#version 450", '#version 450\n#include "shared/tint.inc"')
                        .replace("vec4(fragColor,", "vec4(TINT * fragColor,"))
        press()
        wait("applied 1 stages | 1 pipeline")
        red = screenshot()
        check(red != before, "Triangle color did not change")
        include.write_text("#error broken_include\n")
        press()
        wait("broken_include")
        check(screenshot() == red, "Failed compilation changed the picture")
        frag.write_text(original.replace("location = 0) out", "location = 1) out"))
        press()
        wait("shader interface changed")
        check(screenshot() == red, "Incompatible shader replaced live pipeline")
        include.write_text("#define TINT vec3(1,0,0)\n")
        frag.write_text(original.replace("#version 450", '#version 450\n#include "shared/tint.inc"')
                        .replace("vec4(fragColor,", "vec4(TINT * fragColor,"))
        press(0x75)
        wait("applied 0 stages | 0 pipelines", 2)
        # Watching every GLSL file would trigger an unnecessary worker for this edit.
        log = root / "3.log"
        before_edit = log.read_text(errors="replace").count("shader reload | compiling")
        (include.parent / "unused.glsl").write_text("#error not_a_dependency\n")
        time.sleep(1.3)
        text = (root / "3.log").read_text(errors="replace")
        check(text.count("shader reload | compiling") == before_edit, "Unrelated include triggered a reload")
        include.write_text("#define TINT vec3(0,1,0)\n")
        wait("applied 1 stages | 1 pipeline", 2)
        check(screenshot() != red, "Include edit did not change live rendering")
        frag.write_text(original)
        wait("applied 1 stages | 1 pipeline", 3)
        check(screenshot() == before, "Original shader did not return")

    def tessellation(wait, press, screenshot):
        stage = tutorials / "Tessellation.tese"
        stage.write_text(stage.read_text().replace("p.y += heightAt", "p.y += 0.5 * heightAt"))
        press()
        wait("applied 1 stages | ")
        text = (root / "40.log").read_text(errors="replace")
        check(re.search(r"applied 1 stages \| [1-9]", text), "No tessellation pipeline replaced")

    def pbr(wait, press, screenshot):
        fragment = tutorials / "PBRIBL.frag"
        compute = tutorials / "PBRIBL_convolution.comp"
        original = compute.read_text()
        fragment.write_text(fragment.read_text().replace("vec4(result, 1.0)", "vec4(.8 * result, 1.0)"))
        compute.write_text(original + "\n#error broken_batch\n")
        press()
        wait("broken_batch")
        compute.write_text(original.replace("vec4(result / max", "vec4(.75 * result / max"))
        press()
        wait("applied 2 stages | 2 pipelines")
        press()
        wait("applied 0 stages | 0 pipelines", 2)

    exercise(exe, root, source, "3", triangle)
    exercise(exe, root, source, "40", tessellation, ui=True)
    exercise(exe, root, source, "36", pbr)


if __name__ == "__main__":
    try:
        for name in ("python", "cmake", "glslc", "spirv-cross", "spirv-val"):
            tool(name)
    except RuntimeError as error:
        print(error)
        sys.exit(77)
    with tempfile.TemporaryDirectory(prefix="Shader reload ") as directory:
        run(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve(), Path(directory))
