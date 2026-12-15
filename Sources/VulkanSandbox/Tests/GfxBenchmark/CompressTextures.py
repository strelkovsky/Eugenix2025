"""Build the optional Bistro DDS cache. Requires DirectXTex texconv, no Python packages."""

import argparse
import json
import os
from pathlib import Path
import struct
import subprocess
import tempfile
from urllib.parse import unquote


ROOT = Path(__file__).resolve().parents[4]
FORMATS = {"BC7_UNORM_SRGB": 99, "BC7_UNORM": 98, "BC5_UNORM": 83}


def scene_directory():
    override = os.getenv("EUGENIX_BISTRO")
    if override:
        return Path(override)
    local = ROOT / "Bin/x64/Niagara/Bistro"
    return local if (local / "bistro.gltf").is_file() else ROOT.parent / "Repo/Bin/x64/Niagara/Bistro"


def maps(scene):
    document = json.loads((scene / "bistro.gltf").read_bytes())
    for material in document["materials"]:
        pbr = material.get("pbrMetallicRoughness", {})
        specular = material.get("extensions", {}).get("KHR_materials_specular", {})
        for slot, fmt in ((pbr.get("baseColorTexture"), "BC7_UNORM_SRGB"),
                          (material.get("emissiveTexture"), "BC7_UNORM_SRGB"),
                          (specular.get("specularTexture"), "BC7_UNORM"),
                          (material.get("normalTexture"), "BC5_UNORM")):
            if slot is None:
                continue
            texture = document["textures"][slot["index"]]
            source = (scene / unquote(document["images"][texture["source"]]["uri"])).resolve()
            if source.suffix.lower() != ".png" or not source.is_relative_to(scene):
                raise ValueError(f"Expected an external Bistro PNG: {source}")
            yield source, fmt


def valid(source, target, fmt):
    if not target.is_file() or target.stat().st_mtime_ns < source.stat().st_mtime_ns:
        return False
    with source.open("rb") as file:
        width, height = struct.unpack(">2I", file.read(24)[16:])
    with target.open("rb") as file:
        header = file.read(148)
    if len(header) != 148:
        return False
    levels = max(width, height).bit_length()
    h = struct.unpack("<37I", header)
    if (h[:2] != (0x20534444, 124) or h[3:5] != (height, width) or h[6] > 1 or h[7] != levels
            or h[19] != 32 or not h[20] & 4 or h[21] != 0x30315844 or h[28] != 0
            or h[32:36] != (FORMATS[fmt], 3, 0, 1) or (h[36] & 7) == 2):
        return False
    size = 148
    for _ in range(levels):
        size += ((width + 3) // 4) * ((height + 3) // 4) * 16
        width, height = max(1, width // 2), max(1, height // 2)
    return target.stat().st_size == size


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scene", type=Path, default=scene_directory())
    parser.add_argument("--output", type=Path, default=os.getenv("EUGENIX_BISTRO_DDS") or ROOT / "Build/BistroTextures")
    parser.add_argument("--texconv", default=os.getenv("TEXCONV") or "texconv.exe")
    parser.add_argument("--force", action="store_true", help="Rebuild even when cached DDS files are current")
    args = parser.parse_args()
    scene, output = args.scene.resolve(), args.output.resolve()
    batches = {}
    sources = set(maps(scene))
    for source, fmt in sorted(sources):
        folder = output / fmt / source.parent.relative_to(scene)
        target = folder / source.with_suffix(".dds").name
        if args.force or not valid(source, target, fmt):
            batches.setdefault((folder, fmt), []).append(source)

    built = 0
    for (folder, fmt), files in batches.items():
        folder.mkdir(parents=True, exist_ok=True)
        for start in range(0, len(files), 32):
            # Keep the last working cache until texconv has written and validated the replacement.
            with tempfile.TemporaryDirectory(dir=folder) as temp:
                batch = files[start:start + 32]
                options = ["-nologo", "-dx10", "-m", "0", "-if", "BOX", "-sepalpha", "-f", fmt]
                options += ["-srgb"] if fmt == "BC7_UNORM_SRGB" else ["--ignore-srgb"]
                subprocess.run([args.texconv, *options, "-o", temp, *batch], check=True)
                for source in batch:
                    result = Path(temp) / source.with_suffix(".dds").name
                    if not valid(source, result, fmt):
                        raise ValueError(f"Unexpected DDS output for {source} ({fmt})")
                    result.replace(folder / result.name)
                    built += 1
    print(f"Bistro DDS | {built} converted | {len(sources) - built} up to date | {output}")


if __name__ == "__main__":
    main()
