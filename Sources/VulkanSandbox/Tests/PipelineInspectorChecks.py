"""Verify live pipeline counts, actual binds, both sample families and a hot swap."""
from pathlib import Path
import os
import re
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from ResourceInspectorChecks import check, verify
from ShaderReloadChecks import exercise, tool


def sample(exe, number, expected, *args):
    result = subprocess.run([exe, number, "--pipelines", "--frames", "10", *args],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
    log = result.stdout.decode(errors="replace")
    check(result.returncode == 0, log[-3000:])
    verify(log)
    rows = re.findall(r"Pipeline #\d+ (GFX|CS) (\S+) stages=(\d+) binds=(\d+) bindings=(\d+) mappings=0", log)
    check(sorted(rows) == sorted(expected), log[-3000:])
    check("GPU pipelines shutdown: live=0" in log, log[-3000:])
    print(number, rows, flush=True)


def replacement(exe, shaders, root):
    try:
        for name in ("python", "cmake", "glslc", "spirv-cross", "spirv-val"):
            tool(name)
    except RuntimeError as error:
        print("Hot reload unavailable", error)
        return
    source = root / "Vulkan shaders"
    folder = source / "TriangleApp"
    shutil.copytree(shaders / "TriangleApp", folder, ignore=shutil.ignore_patterns("*.spv"))

    def change(wait, press, screenshot):
        press(ord("P"))  # Ctrl+P
        wait("Pipeline #1 GFX main.frag stages=2 binds=1")
        frag = folder / "main.frag"
        original = frag.read_text()
        changed = original.replace("vec4(fragColor,", "vec4(0.5 * fragColor,")
        check(changed != original, "Missing fragment color")
        frag.write_text(changed)
        press()  # Ctrl+F5
        wait("applied 1 stages | 1 pipeline")
        wait("Pipeline #2 GFX main.frag stages=2 binds=1")
        wait("GPU pipelines: graphics=1 compute=0 active=1 binds=1", 2)

    exercise(exe, root, source, "3", change, ui=True)
    log = (root / "3.log").read_text(errors="replace")
    verify(log)
    check("GPU pipelines shutdown: live=0" in log, log[-3000:])


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="Pipeline inspector ") as directory:
        os.environ["EUGENIX_VK_PIPELINE_CACHE_DIR"] = directory
        result = subprocess.run([exe, "5", "--no-ui", "--pipelines", "--frames", "2"], timeout=10)
        check(result.returncode == 2, "--pipelines requires UI")
        sample(exe, "4", [("GFX", "main_ubo.frag", "2", "1", "1")])
        sample(exe, "5", [("GFX", "main_ubo_textured.frag", "2", "1", "2")], "--frames-in-flight", "1")
        sample(exe, "76", [("CS", "ComputeImage_compute.comp", "1", "1", "15"),
                           ("GFX", "ComputeImage_screen.frag", "2", "1", "15"),
                           ("GFX", "lessonPresent.frag", "2", "1", "15")], "--timeline")
        replacement(exe, Path(sys.argv[2]).resolve(), Path(directory))
