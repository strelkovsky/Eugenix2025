"""Exercise the same compiler and cache used by the build and the reload worker."""
from pathlib import Path
import os
import sys
import tempfile

sys.dont_write_bytecode = True
from ReloadShaders import SCRIPT, build, invoke, tool


def check(ok, message):
    if not ok:
        raise RuntimeError(message)


def exercise(root):
    source, output = root / "shader tree", root / "binaries"
    tutorials = source / "Tutorials"
    shared = tutorials / "shared files"
    shared.mkdir(parents=True)
    leaf = shared / "shade.inc"
    leaf.write_text("#define SHADE 0.25\n")
    (shared / "palette.glsl").write_text('#include "shade.inc"\n')
    shader = '#version 460\n#include "shared files/palette.glsl"\nlayout(location=0) out vec4 c;\n'
    for name in ("first.frag", "second.frag"):
        (tutorials / name).write_text(shader + "void main(){c = vec4(SHADE);}\n")
    (tutorials / "other.vert").write_text("#version 460\nvoid main(){gl_Position=vec4(0);}\n")

    def compile_group(*expected):
        log = invoke(tool("cmake"), "-DGROUP=TutorialShaders", f"-DSOURCE={source.as_posix()}",
                     f"-DOUTPUT={output.as_posix()}", f"-DGLSLC={Path(tool('glslc')).as_posix()}", "-P", SCRIPT)
        compiled = [line.split()[-1] for line in log.splitlines() if line.startswith("-- Compiling ")]
        check(sorted(compiled) == sorted(expected), f"Expected {expected}, got {compiled}")

    both = ("first.frag", "second.frag")
    compile_group(*both, "other.vert")
    binary = output / "first.frag.spv"
    start = binary.stat().st_mtime_ns
    (tutorials / "unused.glsl").write_text("#error not_a_dependency\n")
    leaf.touch()
    compile_group()
    check(binary.stat().st_mtime_ns == start, "Cache hit rewrote the binary")
    timestamp = leaf.stat().st_mtime_ns
    leaf.write_text("#define SHADE 0.50\n")
    os.utime(leaf, ns=(timestamp, timestamp))
    compile_group(*both)
    valid = binary.read_bytes()
    binary.write_bytes(b"damaged")
    compile_group("first.frag")
    check(binary.read_bytes() == valid, "Damaged binary was not recovered")
    binary.unlink()
    compile_group("first.frag")
    leaf.unlink()
    try:
        compile_group()
    except RuntimeError as error:
        check("shade.inc" in str(error), f"Unexpected compiler failure: {error}")
    else:
        raise RuntimeError("Missing nested include was ignored")
    check(binary.read_bytes() == valid, "Failed compilation replaced a good binary")
    leaf.write_text("#define SHADE 0.50\n")
    compile_group()

    def reload(previous, generation, expected):
        target = root / str(generation)
        target.mkdir()
        (target / "stages.txt").write_text("first.frag\nother.vert\n")
        build(source, previous, target, output, None)
        compiled = (target / "compiled.txt").read_text().splitlines()
        check(compiled == expected, f"Unexpected reload work: {compiled}")
        check((target / "other.vert.spv").read_bytes() == (output / "other.vert.spv").read_bytes(),
              "Incomplete reload snapshot")
        return target

    one = reload(output, 1, [])
    leaf.write_text("#define SHADE 0.75\n")
    two = reload(one, 2, ["first.frag vulkan1.3"])
    check((two / "changed.txt").read_text().splitlines() == ["first.frag"], "Incorrect change list")
    three = reload(two, 3, [])
    check((three / "first.frag.spv").read_bytes() == (two / "first.frag.spv").read_bytes() != valid,
          "The last good snapshot must take precedence over the installed binaries")
    duplicate = root / "duplicate"
    duplicate.mkdir()
    (duplicate / "stages.txt").write_text("first.frag\nfirst.frag\n")
    try:
        build(source, three, duplicate, output, None)
    except RuntimeError as error:
        check("Duplicate SPIR-V output" in str(error), f"Unexpected duplicate failure: {error}")
    else:
        raise RuntimeError("Two stages were allowed to overwrite the same output")
    print("Shader build | nested includes, content keys, recovery and private snapshots verified")


if __name__ == "__main__":
    try:
        for name in ("cmake", "glslc", "spirv-cross", "spirv-val"):
            tool(name)
    except RuntimeError as error:
        print(error)
        sys.exit(77)
    with tempfile.TemporaryDirectory(prefix="Shader build ") as directory:
        exercise(Path(directory))
