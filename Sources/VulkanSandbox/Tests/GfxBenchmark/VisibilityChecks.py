"""Switch frustum, Hi-Z and the F10 master in one running Bistro instance."""

import argparse
import os
from pathlib import Path
import re
import statistics
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroWindowTest import run_window


def check_run(log, frustum, occlusion, cones):
    required = [f"Bistro visibility tests | frustum {frustum} | Hi-Z {occlusion}",
                f"Bistro meshlet culling {frustum} |", f"Bistro temporal {occlusion} |",
                "Bistro submission taskshader |", f"Bistro cones {cones} |",
                "Bistro mesh queries on | 600 samples", "| 0 frames differ from visibility"]
    if not all(token in log for token in required):
        raise RuntimeError(log)
    if ("Bistro pyramid " in log) != (occlusion == "on"):
        raise RuntimeError(log)
    if "Bistro GPU culling (" in log:
        expected = "Early cull" if occlusion == "on" else "Main cull"
        if expected not in log or ("Hi-Z build " in log) != (occlusion == "on"):
            raise RuntimeError(log)
    counts = re.search(r"(\d+) selected \| (\d+) outside \| (\d+) rendered triangles", log)
    if not counts or (int(counts[2]) > 0) != (frustum == "on"):
        raise RuntimeError(log)
    if occlusion == "on" and not re.search(r"[1-9]\d*\.\d+ hidden", log):
        raise RuntimeError(log)
    if cones == "single" and not re.search(r"cones single \| [1-9]\d*\.\d+ rejected", log):
        raise RuntimeError(log)
    gpu = re.search(r"triangles \| GPU ([\d.]+) ms", log)
    return int(counts[1]), int(counts[3]), float(gpu[1]) if gpu else None


def exercise(exe, folder, repeats):
    # Force cone rejection in the regression test to detect accidental coupling to C.
    cones = "materials" if repeats else "single"
    env = dict(os.environ, EUGENIX_BISTRO_CAMERA="tour", EUGENIX_BISTRO_HOT_RELOAD="off",
               EUGENIX_BISTRO_FRUSTUM="on", EUGENIX_BISTRO_OCCLUSION="on",
               EUGENIX_BISTRO_SUBMISSION="taskshader", EUGENIX_BISTRO_MESH_QUERIES="on",
               EUGENIX_BISTRO_CONES=cones, EUGENIX_BISTRO_CULL_PROFILER="on",
               EUGENIX_BISTRO_SHADING="compute", EUGENIX_BISTRO_SHADOWS="pcf",
               EUGENIX_BISTRO_TEXTURES="full", EUGENIX_BISTRO_PACKING="full",
               EUGENIX_BISTRO_LOD="auto", EUGENIX_BISTRO_PYRAMID="spd",
               EUGENIX_BISTRO_GEOMETRY_CACHE="on")
    runs = [("on", "on", cones)]
    keys = []

    def switch(key, frustum, depth, mode=cones):
        keys.append(key)
        runs.append((frustum, depth, mode))

    for i in range(repeats or 1):
        if i:
            switch("O", "on", "on")
        switch("C", "off", "on")
        switch("O", "off", "off")
        switch("C", "on", "off")
    if not repeats:
        # F10 suppresses both tests and the cones, then restores the previous combination.
        switch(10, "off", "off", "disabled")
        switch(10, "on", "off")
        switch("O", "on", "on")

    def navigate(data, wait, press):
        if any(s in data for s in ("Bistro GPU indirect unavailable", "Bistro taskshader unavailable",
                                   "Bistro mesh queries unavailable")):
            sys.exit(77)
        for index, key in enumerate(keys, 2):
            press(key)
            if key == 10:
                press(2)
            wait(" | 600 frames ", index)

    log = run_window(exe, folder, env, navigate)
    sections = log.split("Bistro camera run | tour")[1:]
    if len(sections) != len(runs):
        raise RuntimeError(log[-4000:])
    results = {}
    selected = set()
    for section, mode in zip(sections, runs):
        count, rendered, ms = check_run(section, *mode)
        selected.add(count)
        results.setdefault(mode, []).append((rendered, ms))
    if len(selected) != 1:
        raise RuntimeError("Culling changed the selected LODs")
    for mode, samples in results.items():
        if len({n for n, _ in samples}) != 1:
            raise RuntimeError(f"Unstable geometry counts for {mode}: {samples}")
        times = [ms for _, ms in samples if ms is not None]
        print(mode, samples[0][0], "triangles, GPU ms", times,
              "median", statistics.median(times) if times else "N/A")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("exe")
    parser.add_argument("--benchmark", type=int, choices=range(1, 11))
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="Bistro visibility ") as temp:
        exercise(args.exe, Path(temp), args.benchmark)
