"""Compare meshlet-only, parent-only and two-level Hi-Z on the same Bistro tour."""

import argparse
import os
from pathlib import Path
import re
import statistics
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroWindowTest import run_window


def measure(log, scope, submission):
    split = re.search(rf"Bistro occlusion scope {scope} \| parent ([\d.]+) meshlets (\d+) triangles "
                      r"\| fine ([\d.]+) meshlets (\d+) triangles", log)
    total = re.search(r"Bistro temporal on .*? ([\d.]+) hidden \| (\d+) triangles skipped", log)
    work = re.search(r"(\d+) selected \| (\d+) outside \| (\d+) rendered triangles", log)
    if not split or not total or not work or f"Bistro submission {submission} |" not in log:
        raise RuntimeError(log)
    if submission != "meshlets" and "| 0 frames differ from visibility" not in log:
        raise RuntimeError(log)
    parent, coarse, meshlets, fine = map(float, split.groups())
    if ((coarse > 0) != (scope != "meshlet") or (fine > 0) != (scope != "primitive") or
            abs(parent + meshlets - float(total[1])) > .11 or abs(coarse + fine - int(total[2])) > 1):
        raise RuntimeError(log)
    selected, outside, rendered = map(int, work.groups())
    # No cone rejection in this comparison. Each printed mean is rounded to a whole triangle.
    if abs(selected - outside - rendered - int(total[2])) > 2:
        raise RuntimeError(log)
    gpu = re.search(r"triangles \| GPU ([\d.]+) ms", log)
    late = re.search(r"\| Late cull ([\d.]+) ms", log)
    return (selected, outside, rendered, int(coarse), int(fine)), gpu and float(gpu[1]), late and float(late[1])


def exercise(args, folder):
    env = dict(os.environ, EUGENIX_BISTRO_CAMERA="tour", EUGENIX_BISTRO_HOT_RELOAD="off",
               EUGENIX_BISTRO_FRUSTUM="on", EUGENIX_BISTRO_OCCLUSION="on",
               EUGENIX_BISTRO_OCCLUSION_SCOPE="meshlet", EUGENIX_BISTRO_SUBMISSION=args.submission,
               EUGENIX_BISTRO_MESH_QUERIES="on", EUGENIX_BISTRO_CULL_PROFILER="on",
               EUGENIX_BISTRO_CONES="off", EUGENIX_BISTRO_TRIANGLES="off",
               EUGENIX_BISTRO_SHADING="compute", EUGENIX_BISTRO_SHADOWS="pcf",
               EUGENIX_BISTRO_TEXTURES="full", EUGENIX_BISTRO_PACKING="full",
               EUGENIX_BISTRO_LOD="auto", EUGENIX_BISTRO_PYRAMID=args.pyramid,
               EUGENIX_BISTRO_GEOMETRY_CACHE="on")
    scopes = ["meshlet", "primitive", "hierarchical"] * (args.benchmark or 1)
    if not args.benchmark:
        scopes.append("meshlet")

    def navigate(data, wait, press):
        if ("Bistro GPU indirect unavailable" in data or f"Bistro {args.submission} unavailable" in data or
                (args.submission != "meshlets" and "Bistro mesh queries unavailable" in data)):
            sys.exit(77)
        for index in range(2, len(scopes) + 1):
            press("K")
            wait(" | 600 frames ", index)

    log = run_window(args.exe, folder, env, navigate)
    sections = log.split("Bistro camera run | tour")[1:]
    if len(sections) != len(scopes):
        raise RuntimeError(log[-4000:])
    results = {}
    geometry = set()
    for section, scope in zip(sections, scopes):
        counts, gpu, late = measure(section, scope, args.submission)
        geometry.add(counts[:2])
        results.setdefault(scope, []).append((counts, gpu, late))
    if len(geometry) != 1:
        raise RuntimeError("Scope changed LOD or frustum selection")
    for scope, samples in results.items():
        if len({s[0] for s in samples}) != 1:
            raise RuntimeError(f"Unstable geometry for {scope}: {samples}")
        print(scope, "rendered, parent saved, fine saved", samples[0][0][2:])
        for index, name in [(1, "GPU"), (2, "Late cull")]:
            times = [s[index] for s in samples if s[index] is not None]
            print(name, "ms", times, "median", statistics.median(times) if times else "N/A")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("exe")
    parser.add_argument("--submission", choices=("meshlets", "meshshader", "taskshader"), default="taskshader")
    parser.add_argument("--pyramid", choices=("mips", "spd"), default="spd")
    parser.add_argument("--benchmark", type=int, choices=range(1, 11))
    with tempfile.TemporaryDirectory(prefix="Bistro Hi-Z ") as temp:
        exercise(parser.parse_args(), Path(temp))
