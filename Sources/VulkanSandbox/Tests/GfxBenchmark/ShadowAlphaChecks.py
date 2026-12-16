"""Verify ray opacity flags and optionally compare all variants on the Bistro tour."""

import argparse
import os
import re
import statistics
import subprocess
import sys


def run(exe, mode, clas, benchmark):
    settings = dict(SHADOW_ALPHA=mode, SHADOWS="checkerboard", SHADOW_PROFILER="on",
                    CLAS="on" if clas else "off", BLAS_COMPACTION="off" if clas else "on",
                    RT_LOD="auto", RT_LOD_ERROR="0.01", AS_BUILD="trace", OMM="off",
                    TEXTURES="full", PACKING="full", GEOMETRY_CACHE="on",
                    SHADING="compute", LOD="auto", PYRAMID="spd", MESHOPT="full",
                    MESHLET_BUILD="hybrid", MESHLET_TRIANGLES="96", MESH_GROUP_SIZE="32",
                    SUBMISSION="meshshader" if benchmark else "direct", DESCRIPTOR_HEAP="on" if benchmark else "off")
    env = {k: v for k, v in os.environ.items() if not k.startswith("EUGENIX_BISTRO_")}
    env.update({"EUGENIX_BISTRO_" + key: value for key, value in settings.items()})
    result = subprocess.run([exe, "81", "--frames-in-flight", "2", "--frames", "664"],
                            env=env, timeout=100, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, errors="replace")
    log = result.stdout
    if result.returncode or any(s in log for s in ("VUID-", "SYNC-HAZARD", "[Error]", "ERROR VALIDATION")):
        raise RuntimeError(log)
    if "Bistro ray queries unavailable" in log or "Bistro GPU passes: N/A" in log:
        print("Ray queries or GPU timestamps unavailable")
        sys.exit(77)
    if clas and "Bistro CLAS unavailable" in log:
        return None
    if benchmark and ("Bistro submission meshshader |" not in log or "Bistro descriptor heaps on" not in log or
                      ("Bistro CLAS moved |" if clas else "Bistro BLAS compacted |") not in log):
        raise RuntimeError(log)

    def match(pattern):
        found = re.search(pattern, log)
        if not found:
            raise RuntimeError(f"Missing {pattern}\n{log}")
        return found

    counts = match(rf"Bistro shadow alpha \| {mode} \| (\d+) / (\d+) opaque groups \| (\d+) / (\d+) triangles")
    groups, all_groups, triangles, total = map(int, counts.groups())
    if mode == "alpha":
        if groups or triangles:
            raise RuntimeError(log)
    elif not (0 < groups < all_groups and 0 < triangles < total):
        raise RuntimeError(log)
    if total != int(match(r"Bistro RT LOD auto .* -> (\d+) triangles")[1]):
        raise RuntimeError(log)
    shadows = match(r"Bistro GPU shadows \(600 frames\) \| Trace ([\d.]+) ms .* Total ([\d.]+) ms")
    frame = float(match(r"triangles \| GPU ([\d.]+) ms .* \(600 queries\)")[1])
    size = float(match(r"Bistro shadows checkerboard \| AS ([\d.]+) MiB")[1])
    return groups, all_groups, triangles, total, size, float(shadows[1]), float(shadows[2]), frame


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe")
    parser.add_argument("--benchmark", type=int, default=0, metavar="N", help="repeat both AS paths N times")
    args = parser.parse_args()
    if args.benchmark < 0:
        parser.error("negative repeat count")
    cases = [(backend, mode) for backend in (("blas", "clas") if args.benchmark else ("blas",))
             for mode in ("alpha", "mixed", "opaque")]
    results = {case: [] for case in cases}
    reference = None
    print("run AS mode opaque_groups groups opaque_triangles triangles AS_MiB trace_ms shadows_ms frame_ms")
    for i in range(args.benchmark or 1):
        offset = i % len(cases)
        for case in cases[offset:] + cases[:offset]:
            if case not in results:
                continue
            backend, mode = case
            row = run(args.exe, mode, backend == "clas", args.benchmark)
            if row is None:
                print("skipped", backend, mode, flush=True)
                del results[case]
                continue
            if mode != "alpha":
                if reference is not None and row[:4] != reference:
                    raise RuntimeError("Opacity classification changed across the same RT geometry")
                reference = row[:4]
            print(i + 1, backend, mode, *row, flush=True)
            results[case].append(row)
    if args.benchmark:
        for case, rows in results.items():
            print("median", *case, *map(statistics.median, zip(*rows)))


if __name__ == "__main__":
    main()
