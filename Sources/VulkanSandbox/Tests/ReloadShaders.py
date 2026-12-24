"""Build a private VulkanSandbox SPIR-V snapshot. Invoked by ShaderReload.h, never by normal builds."""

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


def build_bistro(source, previous, target):
    manifest = previous / "Bistro.sources"
    if not manifest.is_file():
        raise RuntimeError("Missing Bistro.sources. Rebuild VulkanSandbox first.")
    # Incremental builds can leave obsolete variants next to the active modules.
    for line in manifest.read_text(encoding="utf-8").splitlines():
        name = line.split()[1] + ".spv"
        if not name.startswith("Bistro") or Path(name).name != name:
            raise ValueError("Invalid shader name in Bistro.sources")
        shutil.copyfile(previous / name, target / name)
    invoke(tool("cmake"), f"-DBISTRO_RELOAD={source.as_posix()}", f"-DBASELINE={manifest.as_posix()}",
           f"-DGLSLC={Path(tool('glslc')).as_posix()}", f"-DWORK={target.as_posix()}/expanded",
           f"-DOUTPUT={target.as_posix()}", "-P", SCRIPT)
    return [path.name for path in (target / "expanded").iterdir()]


SCRIPT = Path(__file__).resolve().parent / "Original" / "CompileShaders.cmake"
LOCAL = SCRIPT.parents[2] / "Shaders"


def build_samples(source, assets, target):
    stages = (target / "stages.txt").read_text(encoding="utf-8").splitlines()
    generated = []
    for name in stages:
        path = Path(name)
        if path.is_absolute() or path.drive or ".." in path.parts or path.suffix not in (
                ".vert", ".frag", ".geom", ".tesc", ".tese", ".comp", ".mesh", ".task"):
            raise ValueError(f"Invalid shader stage: {name}")
        legacy = "/" in name
        if legacy:
            src = source / name
        elif name.startswith("DebugDraw."):
            src = LOCAL / name
        elif name.startswith(("env_", "ScenePBR", "SceneDeferred", "VectorProduct", "simple_pos", "texture_shader_ubo")):
            generated.append(name)
            continue
        else:
            src = source / "Tutorials" / name
        out = target / (name + ".spv")
        out.parent.mkdir(parents=True, exist_ok=True)
        api = "vulkan1.0" if legacy else "vulkan1.3"
        invoke(tool("glslc"), "--target-env=" + api, src, "-o", out)

    if generated:
        # Keep ShaderEnv, instancing and compute variants identical to the regular build.
        invoke(tool("cmake"), f"-DSAMPLE_RELOAD={';'.join(generated)}", f"-DASSETS={assets.as_posix()}",
               f"-Dtutorials={source.as_posix()}/Tutorials", f"-DGLSLC={Path(tool('glslc')).as_posix()}",
               f"-DWORK={target.as_posix()}/expanded", f"-DOUTPUT={target.as_posix()}", "-P", SCRIPT)
    return stages


def build(source, previous, target, assets, binaries, bistro):
    stages = build_samples(source, assets, target)
    if bistro:
        stages.extend(build_bistro(bistro, previous, target))
    # Keep the original contract across generations. Optimization can remove a
    # sampler or input (e.g. a solid debug color), and undo must be able to restore it.
    contracts = previous / "interfaces.json"
    baseline = json.loads(contracts.read_text(encoding="utf-8")) if contracts.exists() else {}
    changed = []
    for name in sorted(stages):
        file = name + ".spv"
        old = previous / file
        if not old.is_file():
            # A pipeline may first appear after the previous snapshot was published.
            old = (assets / "Shaders/Vulkan" if "/" in name else binaries) / file
        new = target / file
        if new.read_bytes() == old.read_bytes():
            continue
        api = "vulkan1.0" if "/" in name else "vulkan1.3"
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
    source, previous, target, assets, binaries = map(Path, sys.argv[1:6])
    try:
        build(source, previous, target, assets, binaries, Path(sys.argv[6]) if len(sys.argv) > 6 else None)
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as error:
        (target / "error.txt").write_text(str(error), encoding="utf-8")
        sys.exit(1)
