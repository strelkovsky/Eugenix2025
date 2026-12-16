"""Exercise the actual Bistro import, cache recovery and GPU upload in a private directory."""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


def run(folder, expected, mode="on", packing="full", filtering="off", lod_error="standard",
        order="scan", build="scan", rt_lod="off", budget="0.003", triangles="124", remap="off",
        generation="independent", weights="default", bounds="aabb", frustum="aabb", cones="float", cone_bounds="apex"):
    env = dict(os.environ, EUGENIX_BISTRO_GEOMETRY_CACHE=mode,
               EUGENIX_BISTRO_CONE_FORMAT=cones, EUGENIX_BISTRO_CONE_BOUNDS=cone_bounds,
               EUGENIX_BISTRO_GEOMETRY_DIR=str(folder), EUGENIX_BISTRO_PACKING=packing,
               EUGENIX_BISTRO_LOD_BOUNDS=bounds, EUGENIX_BISTRO_FRUSTUM_BOUNDS=frustum,
               EUGENIX_BISTRO_LOD_GENERATION=generation, EUGENIX_BISTRO_LOD_WEIGHTS=weights,
               EUGENIX_BISTRO_INDEX_FILTER=filtering, EUGENIX_BISTRO_LOD_ERROR_MODE=lod_error,
               EUGENIX_BISTRO_MESHLET_ORDER=order, EUGENIX_BISTRO_MESHLET_BUILD=build,
               EUGENIX_BISTRO_MESHLET_TRIANGLES=triangles, EUGENIX_BISTRO_VERTEX_REMAP=remap,
               EUGENIX_BISTRO_RT_LOD=rt_lod, EUGENIX_BISTRO_RT_LOD_ERROR=budget,
               EUGENIX_BISTRO_TEXTURES="full", EUGENIX_BISTRO_MESHOPT="full",
               EUGENIX_BISTRO_SUBMISSION="meshshader", EUGENIX_BISTRO_SHADOWS="pcf")
    app = subprocess.run([sys.argv[1], "81", "--frames", "4"], env=env, timeout=90,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
    log = app.stdout
    print(log, flush=True)
    if (app.returncode or f"Bistro geometry cache {expected} |" not in log or
            any(error in log for error in ("ERROR VALIDATION", "VUID-", "SYNC-HAZARD", "[Error]"))):
        raise RuntimeError(f"Bistro cache expected {expected}, exit {app.returncode}")
    if (f"Bistro frustum bounds | {frustum}" not in log or
            f"Bistro camera LOD bounds | {bounds}" not in log or
            f"Bistro LOD weights {weights} |" not in log or
            f"Bistro LOD generation {generation} |" not in log or
            ("Bistro LOD build |" in log) != (expected != "hit")):
        raise RuntimeError(f"Incorrect LOD generation or timing for {generation} on {expected}")
    return [line for line in log.splitlines() if line.startswith(
        ("Bistro |", "Bistro LOD generation ", "Bistro LOD error ", "Bistro index filter ", "Bistro vertex remap ",
         "Bistro LOD weights ", "Bistro meshopt ", "Bistro meshlets |",
         "Bistro meshlet build ", "Bistro LOD0 vertex references ", "Bistro meshlet order ",
         "Bistro cone format ", "Bistro meshlet size ", "Bistro hybrid meshlets ", "Bistro packing ", "Bistro LOD indices"))]


def meshlet_counts(lines):
    line = next(line for line in lines if line.startswith("Bistro meshlets |"))
    return tuple(map(int, re.findall(r"[0-9]+", line)[:3]))


with tempfile.TemporaryDirectory(prefix="BistroCache-", dir=Path.cwd()) as temp:
    root = Path(temp)
    baseline = run(root, "miss")
    original, = root.glob("*.cache")
    if not baseline or run(root, "hit") != baseline:
        raise RuntimeError("Cached geometry differs from the original import")

    if run(root, "hit", bounds="sphere") != baseline:
        raise RuntimeError("Changing camera LOD bounds changed the cooked geometry")

    if run(root, "hit", frustum="sphere") != baseline:
        raise RuntimeError("Changing frustum bounds changed the cooked geometry")

    # Before v5 the meshlet radius slot contained a zero visibility flag.
    with original.open("r+b") as cache:
        cache.seek(4)
        if int.from_bytes(cache.read(4), "little") != 5:
            raise RuntimeError("Unexpected geometry cache version")
        cache.seek(4)
        cache.write((4).to_bytes(4, "little"))
    if run(root, "miss", bounds="sphere") != baseline or run(root, "hit") != baseline:
        raise RuntimeError("Old cache layout was not rebuilt for both LOD bounds")

    # A same-size damaged payload must never reach GPU upload.
    with original.open("r+b") as cache:
        cache.seek(-1, os.SEEK_END)
        last = cache.read(1)
        cache.seek(-1, os.SEEK_END)
        cache.write(bytes([last[0] ^ 1]))
    if run(root, "miss") != baseline or run(root, "hit") != baseline:
        raise RuntimeError("A corrupt cache was not rebuilt correctly")

    plain = run(root, "miss", packing="off")
    if len(list(root.glob("*.cache"))) != 2 or run(root, "hit", packing="off") != plain:
        raise RuntimeError("Packing variants shared a cache entry")

    for count, filtering in enumerate(("exact", "position"), start=3):
        filtered = run(root, "miss", filtering=filtering)
        if (len(list(root.glob("*.cache"))) != count or
                not any(line.startswith(f"Bistro index filter {filtering} |") for line in filtered) or
                run(root, "hit", filtering=filtering) != filtered):
            raise RuntimeError(f"Incorrect cache entry for {filtering} filtering")
    clamped = run(root, "miss", lod_error="clamped")
    if (len(list(root.glob("*.cache"))) != 5 or
            not any(line.startswith("Bistro LOD error clamped |") for line in clamped) or
            run(root, "hit", lod_error="clamped") != clamped):
        raise RuntimeError("Clamped simplification shared or lost its cache entry")
    if any(line.startswith("Bistro meshlet order scan |") for line in baseline):
        optimized = run(root, "miss", order="level1")
        if (len(list(root.glob("*.cache"))) != 6 or
                optimized != [line.replace("meshlet order scan |", "meshlet order level1 |")
                              for line in baseline] or
                run(root, "hit", order="level1") != optimized):
            raise RuntimeError("Meshlet reordering changed the layout or reused another cache entry")
    counts = {}
    for build in ("spatial", "raster", "hybrid"):
        entries = len(list(root.glob("*.cache")))
        cooked = run(root, "miss", build=build)
        if (len(list(root.glob("*.cache"))) != entries + 1 or
                not any(line.startswith(f"Bistro meshlet build {build} |") for line in cooked) or
                run(root, "hit", build=build) != cooked):
            raise RuntimeError(f"Incorrect cache entry for {build} meshlets")
        counts[build] = meshlet_counts(cooked)

    # Fixed ray LOD0 must match the spatial builder only at level zero.
    if counts["hybrid"] != counts["spatial"][:1] + counts["raster"][1:]:
        raise RuntimeError("Incorrect fixed hybrid partition")
    if run(root, "hit", build="hybrid", budget="0.01") != cooked:
        raise RuntimeError("Inactive budget affected fixed hybrid geometry")

    for budget in ("0.003", "0.01"):
        entries = len(list(root.glob("*.cache")))
        options = dict(build="hybrid", rt_lod="auto", budget=budget)
        adaptive = run(root, "miss", **options)
        if (len(list(root.glob("*.cache"))) != entries + 1 or
                not any(line.startswith("Bistro hybrid meshlets |") for line in adaptive) or
                meshlet_counts(adaptive) == counts["hybrid"] or run(root, "hit", **options) != adaptive):
            raise RuntimeError(f"Incorrect hybrid geometry for error {budget}")
        counts["hybrid"] = meshlet_counts(adaptive)
    # The size bit must coexist with the hybrid RT error in the high bits of the key.
    entries = len(list(root.glob("*.cache")))
    options = dict(build="hybrid", rt_lod="auto", budget="0.01")
    small = run(root, "miss", triangles="96", **options)
    if (len(list(root.glob("*.cache"))) != entries + 1 or
            not any(line.startswith("Bistro meshlet size | 64 vertices / 96 triangles |") for line in small) or
            run(root, "hit", triangles="96", **options) != small or
            run(root, "hit", triangles="124", **options) != adaptive):
        raise RuntimeError("Meshlet triangle limits shared or lost a cache entry")
    variants = {}
    for remap in ("exact", "packed"):
        entries = len(list(root.glob("*.cache")))
        variants[remap] = run(root, "miss", triangles="96", remap=remap, **options)
        if (len(list(root.glob("*.cache"))) != entries + 1 or
                not any(line.startswith(f"Bistro vertex remap {remap} |") for line in variants[remap]) or
                run(root, "hit", triangles="96", remap=remap, **options) != variants[remap]):
            raise RuntimeError(f"Incorrect cache entry for {remap} vertex remap")
    entries = len(list(root.glob("*.cache")))
    progressive = dict(**options, triangles="96", remap="packed", generation="progressive")
    chain = run(root, "miss", **progressive)
    # Hybrid can repartition LOD0 when the selected ray level changes. Compare
    # the original triangle counts, not the number of meshlets covering them.
    original_counts = next(line for line in variants["packed"] if line.startswith("Bistro |"))
    if (len(list(root.glob("*.cache"))) != entries + 1 or original_counts not in chain or
            meshlet_counts(chain)[1:] == meshlet_counts(variants["packed"])[1:] or
            run(root, "hit", **progressive) != chain or
            run(root, "hit", triangles="96", remap="packed", **options) != variants["packed"]):
        raise RuntimeError("Progressive LOD corrupted the cached independent chain")
    for weights in ("no_uv", "unit", "niagara"):
        entries = len(list(root.glob("*.cache")))
        weighted = run(root, "miss", weights=weights, **progressive)
        if (len(list(root.glob("*.cache"))) != entries + 1 or original_counts not in weighted or
                meshlet_counts(weighted)[1:] == meshlet_counts(chain)[1:] or
                run(root, "hit", weights=weights, **progressive) != weighted):
            raise RuntimeError(f"Incorrect LOD weights cache entry for {weights}")
    if run(root, "hit", **progressive) != chain:
        raise RuntimeError("LOD weight profiles changed the default progressive chain")
    if run(root, "hit", triangles="96", **options) != small:
        raise RuntimeError("Vertex remapping changed the original hybrid cache")
    if run(root, "hit", rt_lod="auto", budget="0.01") != baseline:
        raise RuntimeError("A cooking variant changed the reference cache")

    if any(line.startswith("Bistro cone format float | 28 bytes/cone") for line in baseline):
        for fmt, shape, size in (("snorm8", "apex", 16), ("float", "sphere", 32), ("snorm8", "sphere", 20)):
            entries = len(list(root.glob("*.cache")))
            variant = dict(cones=fmt, cone_bounds=shape)
            cooked = run(root, "miss", **variant)
            prefix = f"Bistro cone format {fmt} | {size} bytes/cone"
            if (len(list(root.glob("*.cache"))) != entries + 1 or
                    not any(line.startswith(prefix) and line.endswith(f"| bounds {shape}") for line in cooked) or
                    meshlet_counts(cooked) != meshlet_counts(baseline) or run(root, "hit", **variant) != cooked):
                raise RuntimeError(f"Incorrect cone cache entry for {fmt} / {shape}")
        if run(root, "hit") != baseline:
            raise RuntimeError("Cone variants changed the original float apex cache")

    # A file in place of the cache directory must not prevent rendering.
    run(original, "bypass")
