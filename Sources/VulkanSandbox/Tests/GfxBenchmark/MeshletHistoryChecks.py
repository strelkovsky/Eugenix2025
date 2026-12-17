"""Compare both meshlet visibility histories on identical tours, including live switches."""

import argparse
import os
from pathlib import Path
import re
import statistics
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroWindowTest import run_window


def exercise(args, folder):
    env = dict(os.environ, EUGENIX_BISTRO_CAMERA="tour", EUGENIX_BISTRO_HOT_RELOAD="off",
               EUGENIX_BISTRO_SUBMISSION=args.submission, EUGENIX_BISTRO_PYRAMID=args.pyramid,
               EUGENIX_BISTRO_MESHLET_HISTORY="inline", EUGENIX_BISTRO_MESHLET_VIEW="off",
               EUGENIX_BISTRO_OCCLUSION="on", EUGENIX_BISTRO_OCCLUSION_SCOPE=args.scope,
               EUGENIX_BISTRO_FRUSTUM="on", EUGENIX_BISTRO_LOD="auto",
               EUGENIX_BISTRO_CONES="off", EUGENIX_BISTRO_TRIANGLES="off",
               EUGENIX_BISTRO_CULL_PROFILER="on", EUGENIX_BISTRO_MESH_QUERIES="off" if args.benchmark else "on",
               EUGENIX_BISTRO_SHADING="compute", EUGENIX_BISTRO_SHADOWS="pcf",
               EUGENIX_BISTRO_TEXTURES="full", EUGENIX_BISTRO_PACKING="full",
               EUGENIX_BISTRO_GEOMETRY_CACHE="on")
    modes = ["inline", "packed"] * (args.benchmark or 1)
    if not args.benchmark:
        modes.append("inline")

    def navigate(data, wait, press):
        if "Bistro GPU indirect unavailable" in data or f"Bistro {args.submission} unavailable" in data:
            sys.exit(77)
        for index in range(2, len(modes) + 1):
            press("H")
            wait(" | 600 frames ", index)

    log = run_window(args.exe, folder, env, navigate)
    layout = re.search(r"Bistro meshlets \| (\d+) / (\d+) / (\d+) by LOD \| (\d+) batches", log)
    runs = log.split("Bistro camera run | tour")[1:]
    if not layout or len(runs) != len(modes):
        raise RuntimeError(log[-4000:])
    words = {"inline": sum(map(int, layout.groups()[:3])), "packed": 4 * int(layout[4])}
    counts = set()
    for mode, run in zip(modes, runs):
        required = (f"Bistro meshlet history {mode} | {4 * words[mode]} bytes written",
                    f"Bistro submission {args.submission} |", f"Bistro occlusion scope {args.scope} |",
                    "Bistro meshlet culling on |", "Bistro temporal on |", "Bistro LOD auto |")
        if not all(token in run for token in required):
            raise RuntimeError(run)
        if not re.search(r"Bistro temporal on \| [1-9]\d* early \| [1-9]\d* late", run):
            raise RuntimeError(run)
        if "Bistro mesh queries on |" in run and "| 0 frames differ from visibility" not in run:
            raise RuntimeError(run)
        counts.add(tuple(line for line in run.splitlines() if line.startswith(
            ("Bistro meshlet culling ", "Bistro temporal ", "Bistro LOD auto ", "Bistro occlusion scope "))))
    if len(counts) != 1:
        raise RuntimeError(f"History changed visibility: {counts}")

    for mode in words:
        print(mode, 4 * words[mode], "bytes written per late pass")
        if args.benchmark:
            for field in ("Early cull", "Late cull", "Total cull", "GPU"):
                times = [float(re.search(rf"\| {field} ([\d.]+) ms", run)[1])
                         for name, run in zip(modes, runs) if name == mode]
                print(field, "ms", times, "median", statistics.median(times))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("exe")
    parser.add_argument("--submission", choices=("meshlets", "meshshader", "taskshader"), default="taskshader")
    parser.add_argument("--pyramid", choices=("mips", "spd"), default="spd")
    parser.add_argument("--scope", choices=("meshlet", "primitive", "hierarchical"), default="hierarchical")
    parser.add_argument("--benchmark", type=int, choices=range(1, 11))
    with tempfile.TemporaryDirectory(prefix="BistroHistory") as temp:
        exercise(parser.parse_args(), Path(temp))
