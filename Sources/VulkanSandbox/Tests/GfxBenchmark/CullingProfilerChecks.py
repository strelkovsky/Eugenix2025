"""Check the GPU breakdown against the original pass and frame timestamps on the Bistro tour."""

import os
import re
import subprocess
import sys


def timings(log, label):
    match = re.search(rf"Bistro GPU {label} \(600 frames\)(.*)", log)
    if not match:
        raise RuntimeError(log)
    return {name: float(ms) for name, ms in re.findall(r"\| ([^|]+?) ([\d.]+) ms", match[1])}


def run(mode, streams, enabled=True):
    env = dict(os.environ, EUGENIX_BISTRO_SUBMISSION=mode, EUGENIX_BISTRO_SHADING="forward",
               EUGENIX_BISTRO_SHADOWS="pcf", EUGENIX_BISTRO_PYRAMID="mips",
               EUGENIX_BISTRO_CULL_PROFILER="on" if enabled else "off",
               EUGENIX_BISTRO_TEXTURES="full", EUGENIX_BISTRO_GEOMETRY_CACHE="on")
    result = subprocess.run([sys.argv[1], "81", "--frames-in-flight", "2" if enabled else "1",
                             "--frames", "664"], env=env, timeout=100, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True, errors="replace")
    log = result.stdout
    if result.returncode or any(s in log for s in ("VUID-", "SYNC-HAZARD", "[Error]", "ERROR VALIDATION")):
        raise RuntimeError(log)
    if "Bistro GPU indirect unavailable" in log or f"Bistro {mode} unavailable" in log:
        print(f"{mode} unavailable")
        sys.exit(77)
    if f"Bistro submission {mode} |" not in log:
        raise RuntimeError(log)
    frame = re.search(r"triangles \| GPU ([\d.]+) ms .* \(600 queries\)", log)
    if not frame and "Bistro GPU passes: N/A" in log and " | GPU " not in log:
        print("GPU timestamps unavailable")
        sys.exit(77)
    passes = timings(log, "passes")
    # Pass times are printed to four decimals and the frame to three.
    if not frame or abs(sum(passes.values()) - float(frame[1])) > .00051 + .00005 * len(passes):
        raise RuntimeError(log)
    if not streams:
        if "Bistro GPU culling (" in log:
            raise RuntimeError(log)
        print(mode, "no split", flush=True)
        return

    split = timings(log, "culling")
    expected = set()
    totals = {}
    for stream, label, gather in streams:
        subtotal = 0.
        for stage in ("cull", "gather", "draw"):
            if stage == "gather" and not gather:
                continue
            key = f"{stream} {stage}"
            expected.add(key)
            subtotal += split[key]
            totals[stage] = totals.get(stage, 0.) + split[key]
        if abs(subtotal - passes[label]) > .00021:
            raise RuntimeError(log)
    if len(streams) > 1:
        for stage, ms in totals.items():
            key = f"Total {stage}"
            expected.add(key)
            if abs(split[key] - ms) > .00016:
                raise RuntimeError(log)
    if split.keys() != expected:
        raise RuntimeError(log)
    print(mode, split, flush=True)


run("direct", [])
run("mdi", [("Main", "Geometry + lighting", False)])
run("bindless", [("Main", "Geometry + lighting", True)])
run("hiz", [("Depth", "Depth prepass", False), ("Main", "Geometry + lighting", True)])
run("temporal", [("Early", "Early geometry", True), ("Late", "Late geometry", True)])
run("temporal", [], enabled=False)
