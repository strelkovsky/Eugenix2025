"""Check Bistro AS preferences, or compare the same shadow workload with --benchmark N."""

import argparse
import os
import re
import statistics
import subprocess
import sys


def run(exe, variant, hint, benchmark):
    compact = variant in ("compact", "compact-omm")
    opacity = variant in ("omm", "compact-omm")
    clusters = variant in ("clas", "raw")
    settings = dict(AS_BUILD=hint, BLAS_COMPACTION="on" if compact else "off",
                    OMM="on" if opacity else "off", CLAS={"clas": "on", "raw": "raw"}.get(variant, "off"),
                    SHADING="compute", SHADOWS="checkerboard", SHADOW_PROFILER="on", CULL_PROFILER="on",
                    RT_LOD="auto", RT_LOD_ERROR="0.01", GEOMETRY_CACHE="on", TEXTURES="full", PACKING="full",
                    SUBMISSION="meshshader" if benchmark else "direct", DESCRIPTOR_HEAP="on" if benchmark else "off",
                    PYRAMID="spd", LOD="auto", MESHLET_BUILD="hybrid", MESHLET_TRIANGLES="96", MESH_GROUP_SIZE="32",
                    MESH_QUERIES="off", TRIANGLES="off", MESHOPT="full")
    # Keep launch settings from other experiments out of the comparison.
    env = {k: v for k, v in os.environ.items() if not k.startswith("EUGENIX_BISTRO_")}
    env.update({"EUGENIX_BISTRO_" + k: v for k, v in settings.items()})
    result = subprocess.run([exe, "81", "--frames-in-flight", "2", "--frames", "664"],
                            env=env, timeout=100, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, errors="replace")
    log = result.stdout
    if result.returncode or any(s in log for s in ("VUID-", "SYNC-HAZARD", "[Error]", "ERROR VALIDATION")):
        raise RuntimeError(log)
    if "Bistro ray queries unavailable" in log or "Bistro GPU passes: N/A" in log:
        print("Ray queries or GPU timestamps unavailable")
        sys.exit(77)
    if "Bistro shadows checkerboard |" not in log or "Bistro RT LOD auto | error 0.01 " not in log:
        raise RuntimeError(log)
    if benchmark and any(s not in log for s in ("Bistro submission meshshader |", "Bistro descriptor heaps on",
                                                "Bistro meshlet build hybrid", "Bistro shading compute |")):
        raise RuntimeError("Benchmark requires mesh shaders, descriptor heaps and compute lighting\n" + log)

    def match(pattern):
        found = re.search(pattern, log)
        if not found:
            raise RuntimeError(f"Missing {pattern}\n{log}")
        return found

    def enabled(label):
        return match(rf"Bistro {label} (on|off)\b")[1] == "on"

    # Never label a driver fallback as the requested configuration.
    if (enabled("OMM"), enabled("CLAS"), enabled("BLAS compaction"), "Bistro CLAS moved |" in log) != (
            opacity, clusters, compact, variant == "clas"):
        if benchmark and ("unavailable" in log or "skipped" in log or "initialization failed" in log):
            return None
        raise RuntimeError(log)

    tuning = match(rf"Bistro AS tuning \| {hint or 'trace'} \| scratch ([\d.]+) MiB \| "
                   r"AS \+ OMM ([\d.]+) MiB \| GPU setup ([\d.]+) ms")
    scratch, resident, setup = map(float, tuning.groups())
    build = float(match(r"Bistro GPU AS build \| ([\d.]+) ms")[1])
    bake = float(match(r"Bistro GPU OMM bake \| ([\d.]+) ms")[1]) if opacity else 0
    move = 0
    if compact or variant == "clas":
        move = float(match(r"Bistro GPU (?:BLAS copy|CLAS move \+ CBLAS) \+ TLAS \| ([\d.]+) ms")[1])
    size = float(match(r"Bistro shadows checkerboard \| AS ([\d.]+) MiB")[1])
    retained = float(match(r"Bistro OMM bake .* retained ([\d.]+) MiB")[1]) if opacity else 0
    if abs(setup - build - move - bake) > .00201 or abs(resident - size - retained) > .0151:
        raise RuntimeError(log)
    frame = float(match(r"triangles \| GPU ([\d.]+) ms .* \(600 queries\)")[1])
    shadows = match(r"Bistro GPU shadows \(600 frames\) \| Trace ([\d.]+) ms .* Total ([\d.]+) ms")
    triangles = int(match(r"Bistro RT LOD auto .* -> (\d+) triangles")[1])
    return triangles, build, bake, move, setup, scratch, resident, float(shadows[1]), float(shadows[2]), frame


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe")
    parser.add_argument("--benchmark", type=int, default=0, metavar="N", help="repeat each variant N times")
    args = parser.parse_args()
    if args.benchmark < 0:
        parser.error("negative repeat count")
    if not args.benchmark:
        for hint in ("", "default", "build"):
            print(hint or "implicit trace", run(args.exe, "blas", hint, False), flush=True)
        return

    cases = [(v, h) for v in ("blas", "compact", "compact-omm", "clas") for h in ("trace", "default", "build")]
    cases += [("omm", "trace"), ("raw", "trace")]
    results = {case: [] for case in cases}
    count = None
    print("run variant hint triangles build_ms bake_ms copy_ms setup_ms scratch_MiB resident_MiB "
          "trace_ms shadows_ms frame_ms", flush=True)
    for i in range(args.benchmark):
        offset = i * len(cases) // args.benchmark
        for case in cases[offset:] + cases[:offset]:
            if case not in results:
                continue
            values = run(args.exe, *case, True)
            if values is None:
                print("skipped", *case, flush=True)
                del results[case]
                continue
            if count is not None and values[0] != count:
                raise RuntimeError("RT geometry changed between runs")
            count = values[0]
            print(i + 1, *case, *values, flush=True)
            results[case].append(values)
    for case, rows in results.items():
        print("median", *case, *map(statistics.median, zip(*rows)))


if __name__ == "__main__":
    main()
