"""Build a private VulkanSandbox SPIR-V snapshot. Invoked by ShaderReload.h, never by normal builds."""

import json
import os
import re
from pathlib import Path
import shutil
import subprocess
import sys


def tool(name):
    sdk = os.getenv("VULKAN_SDK")
    if sdk:
        path = shutil.which(name, path=str(Path(sdk) / "Bin"))
        if path:
            return path
    path = shutil.which(name)
    if not path:
        raise RuntimeError(f"{name} not found. Check PATH and VULKAN_SDK.")
    return path


def invoke(*args):
    result = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, errors="replace", timeout=120,
                            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    if result.returncode:
        raise RuntimeError(result.stdout.strip() or f"{args[0]} failed ({result.returncode})")
    return result.stdout


def interface(path):
    # Optimized SPIR-V uses unstable numeric IDs. Compare the reflected data layout
    # and bindings, not the IDs, generated names or resource declaration order.
    reflection = json.loads(invoke(tool("spirv-cross"), path, "--reflect"))
    types = reflection.pop("types", {})

    def normalize(obj):
        if isinstance(obj, dict):
            # SPIRV-Cross's variable_id is internal to one binary. The stable SpecId is "id".
            return {k: normalize(v) for k, v in obj.items() if k not in ("name", "variable_id")}
        if isinstance(obj, list):
            return [normalize(v) for v in obj]  # Member order is significant.
        if isinstance(obj, str) and obj in types:
            return normalize(types[obj])
        return obj

    return {k: sorted(json.dumps(normalize(v), sort_keys=True) for v in values)
            for k, values in reflection.items()}


SCRIPT = Path(__file__).resolve().parent / "Original" / "CompileShaders.cmake"


def build(source, previous, target, binaries, bistro):
    stages = (target / "stages.txt").read_text(encoding="utf-8").splitlines()
    for name in stages:
        if not re.fullmatch(r"(?:[a-zA-Z0-9_-]+/)?[a-zA-Z0-9_.-]+\.(vert|frag|geom|tesc|tese|comp|mesh|task)", name):
            raise ValueError(f"Invalid shader stage: {name}")

    args = [tool("cmake"), "-DGROUP=Reload", f"-DSOURCE={source.as_posix()}",
            f"-DGLSLC={Path(tool('glslc')).as_posix()}", f"-DWORK={target.as_posix()}/expanded",
            f"-DOUTPUT={target.as_posix()}", f"-DPREVIOUS={previous.as_posix()}",
            f"-DBINARIES={binaries.as_posix()}"]
    if bistro:
        args.append(f"-DBISTRO_RELOAD={bistro.as_posix()}")
    invoke(*args, "-P", SCRIPT)
    for name in stages:
        if not (target / (name + ".spv")).is_file():
            raise RuntimeError(f"Missing shader source or variant: {name}")

    # Keep the original contract across generations. Optimization can remove a
    # sampler or input (e.g. a solid debug color), and undo must be able to restore it.
    contracts = previous / "interfaces.json"
    baseline = json.loads(contracts.read_text(encoding="utf-8")) if contracts.exists() else {}
    changed = []
    # The driver has copied unchanged binaries and their dependency records into the
    # candidate. Only stages actually compiled in this generation can change the ABI.
    compiled = (target / "compiled.txt").read_text(encoding="utf-8").splitlines()
    for record in sorted(compiled):
        name, api = record.split()
        file = name + ".spv"
        old = previous / file
        if not old.is_file():
            # A pipeline may first appear after the previous snapshot was published.
            old = binaries / file
        new = target / file
        if new.read_bytes() == old.read_bytes():
            continue
        invoke(tool("spirv-val"), "--target-env", api, new)
        if name not in baseline:
            baseline[name] = interface(old)
        original = baseline[name]
        current = interface(new)
        optional = {"textures", "separate_images", "separate_samplers", "ubos", "ssbos",
                    "images", "push_constants", "acceleration_structures"}
        if name.endswith(".frag"):
            optional.add("inputs")
        for key in original.keys() | current.keys():
            before, after = original.get(key, []), current.get(key, [])
            if after != before and not (key in optional and set(after) <= set(before)):
                raise RuntimeError(f"{name}: shader interface changed ({key}). Rebuild VulkanSandbox.")
        changed.append(name)
    (target / "interfaces.json").write_text(json.dumps(baseline), encoding="utf-8")
    (target / "changed.txt").write_text("".join(name + "\n" for name in changed), encoding="utf-8")


if __name__ == "__main__":
    source, previous, target, binaries = map(Path, sys.argv[1:5])
    try:
        build(source, previous, target, binaries, Path(sys.argv[5]) if len(sys.argv) > 5 else None)
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as error:
        (target / "error.txt").write_text(str(error), encoding="utf-8")
        sys.exit(1)
