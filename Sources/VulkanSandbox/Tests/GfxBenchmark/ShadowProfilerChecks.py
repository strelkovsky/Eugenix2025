"""Verify the shadow cost, its components and their place in the Bistro GPU frame."""

import os
import re
import subprocess
import sys


def run(mode, enabled=True, direct=False):
    env = dict(os.environ, EUGENIX_BISTRO_SUBMISSION="direct" if direct else "temporal",
               EUGENIX_BISTRO_SHADING="deferred" if direct else "compute",
               EUGENIX_BISTRO_SHADOWS=mode, EUGENIX_BISTRO_CULL_PROFILER="on",
               EUGENIX_BISTRO_SHADOW_PROFILER="on" if enabled else "off",
               EUGENIX_BISTRO_TEXTURES="full", EUGENIX_BISTRO_GEOMETRY_CACHE="on")
    result = subprocess.run([sys.argv[1], "81", "--frames-in-flight", "1" if direct else "2",
                             "--frames", "664"], env=env, timeout=100, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True, errors="replace")
    log = result.stdout
    if result.returncode or any(s in log for s in ("VUID-", "SYNC-HAZARD", "[Error]", "ERROR VALIDATION")):
        raise RuntimeError(log)
    if "Bistro GPU passes: N/A" in log and " | GPU " not in log:
        print("GPU timestamps unavailable")
        sys.exit(77)
    if mode != "pcf" and "Bistro ray queries unavailable" in log:
        if "Bistro GPU shadows (" in log or "Bistro shadows pcf |" not in log:
            raise RuntimeError(log)
        print("Ray queries unavailable")
        sys.exit(77)

    frame = re.search(r"triangles \| GPU ([\d.]+) ms .* \(600 queries\)", log)
    passes = re.search(r"Bistro GPU passes \(600 frames\)(.*)", log)
    if not frame or not passes or f"Bistro shadows {mode} |" not in log:
        raise RuntimeError(log)
    pattern = r"\| ([^|]+?) ([\d.]+) ms"
    times = {key: float(ms) for key, ms in re.findall(pattern, passes[1])}
    if abs(sum(times.values()) - float(frame[1])) > .00051 + .00005 * len(times):
        raise RuntimeError(log)
    if mode == "pcf" or not enabled:
        if "Bistro GPU shadows (" in log or ("Ray shadows" in times) != (mode != "pcf"):
            raise RuntimeError(log)
        print(mode, "no breakdown", flush=True)
        return

    row = re.search(r"Bistro GPU shadows \(600 frames\)(.*) \| ([\d.]+)% GPU "
                    r"\| p95 ([\d.]+) ms \| p99 ([\d.]+) ms", log)
    if not row or "Bistro GPU AS build |" not in log:
        raise RuntimeError(log)
    stages = {key: float(ms) for key, ms in re.findall(pattern, row[1])}
    total = stages.pop("Total")
    expected = {"Trace": times["Ray shadows"]}
    if mode == "checkerboard":
        expected["Fill"] = times["Shadow fill"]
    if mode != "ray":
        if abs(stages["Temporal"] + stages["Spatial"] - times["Shadow denoise"]) > .00016:
            raise RuntimeError(log)
        expected.update(Temporal=stages["Temporal"], Spatial=stages["Spatial"])
    # The log rounds each interval to four decimals and the GPU share to two.
    if (expected != stages or abs(sum(stages.values()) - total) > .00026 or
            abs(total - float(row[2]) * float(frame[1]) / 100) > .00056 + .00005 * float(frame[1]) or
            not 0 <= float(row[3]) <= float(row[4])):
        raise RuntimeError(log)
    print(mode, stages, total, flush=True)


run("pcf", direct=True)
run("ray", direct=True)
run("soft")
run("checkerboard")
run("checkerboard", enabled=False)
