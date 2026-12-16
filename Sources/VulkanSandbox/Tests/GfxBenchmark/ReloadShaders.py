"""Build a private Bistro SPIR-V snapshot. Invoked by ShaderReload.h, never by normal builds."""

import json
import os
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


def build(source, previous, target):
    manifest = previous / "Bistro.sources"
    if not manifest.is_file():
        raise RuntimeError("Missing Bistro.sources. Rebuild VulkanSandbox first.")
    # Incremental builds can leave obsolete variants next to the active modules.
    for line in manifest.read_text(encoding="utf-8").splitlines():
        name = line.split()[1] + ".spv"
        if not name.startswith("Bistro") or Path(name).name != name:
            raise ValueError("Invalid shader name in Bistro.sources")
        shutil.copyfile(previous / name, target / name)
    script = Path(__file__).resolve().parents[1] / "Original" / "CompileShaders.cmake"
    invoke(tool("cmake"), f"-DBISTRO_RELOAD={source.as_posix()}", f"-DBASELINE={manifest.as_posix()}",
           f"-DGLSLC={Path(tool('glslc')).as_posix()}", f"-DWORK={target.as_posix()}/expanded",
           f"-DOUTPUT={target.as_posix()}", "-P", script)
    # Keep the original contract across generations. Optimization can remove a
    # sampler or input (e.g. a solid debug color), and undo must be able to restore it.
    contracts = previous / "interfaces.json"
    baseline = json.loads(contracts.read_text(encoding="utf-8")) if contracts.exists() else {}
    changed = []
    for path in sorted((target / "expanded").iterdir()):
        old = previous / (path.name + ".spv")
        new = target / old.name
        if new.read_bytes() == old.read_bytes():
            continue
        invoke(tool("spirv-val"), "--target-env", "vulkan1.3", new)
        if path.name not in baseline:
            baseline[path.name] = interface(old)
        original = baseline[path.name]
        current = interface(new)
        optional = {"textures", "separate_images", "separate_samplers", "ubos", "ssbos",
                    "images", "push_constants", "acceleration_structures"}
        if path.suffix == ".frag":
            optional.add("inputs")
        for key in original.keys() | current.keys():
            before, after = original.get(key, []), current.get(key, [])
            if after != before and not (key in optional and set(after) <= set(before)):
                raise RuntimeError(f"{path.name}: shader interface changed ({key}). Rebuild VulkanSandbox.")
        changed.append(path.name)
    (target / "interfaces.json").write_text(json.dumps(baseline), encoding="utf-8")
    (target / "changed.txt").write_text("".join(name + "\n" for name in changed), encoding="utf-8")


if __name__ == "__main__":
    source, previous, target = map(Path, sys.argv[1:])
    try:
        build(source, previous, target)
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as error:
        (target / "error.txt").write_text(str(error), encoding="utf-8")
        sys.exit(1)
