"""Check the packed SSR network against a CPU implementation on real Bistro inputs."""
import math
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from PerformanceTuning import environment


def load_weights(stochastic):
    name = "SSRStochasticWeights.h" if stochastic else "SSRWeights.h"
    text = Path(__file__).with_name(name).read_text(encoding="ascii")
    words = [int(x, 16) for x in re.findall(r"0x([0-9a-f]{8})u", text)]
    return struct.unpack("<272e", struct.pack("<136I", *words))


def check(exe, mode, weights, stochastic):
    env = environment("performance", lighting="pbr", ibl="on", ssr="on", temporal_ssr="on")
    with tempfile.TemporaryDirectory(prefix="SSR-") as directory:
        env.update(EUGENIX_BISTRO_SSR_DENOISER=mode, EUGENIX_BISTRO_SSR_DATA=directory,
                   EUGENIX_BISTRO_STOCHASTIC_SSR="on" if stochastic else "off")
        if stochastic:
            # With a fixed camera and no TAA jitter, confidence can only change with the ray.
            (Path(directory) / "bistro.camera").write_text("BistroCamera 1\n-9 3.6 12 -72 0.9\n")
            env.update(EUGENIX_BISTRO_CAMERA="saved", EUGENIX_BISTRO_CAMERA_DIR=directory,
                       EUGENIX_BISTRO_AA="fxaa", EUGENIX_BISTRO_WEATHER="wet")
        app = subprocess.run([exe, "81", "--frames", "88" if stochastic else "72"],
                             env=env, text=True, errors="replace",
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        log = app.stdout
        if app.returncode or any(s in log for s in ("[Error]", "VUID-", "SYNC-HAZARD", "ERROR VALIDATION")):
            raise RuntimeError(log[-3500:])
        if "Bistro SSR unavailable" in log:
            sys.exit(77)
        active = re.search(r"Bistro SSR denoiser [|] (NV|SCALAR) ", log)
        if not active or (mode == "scalar" and active[1] != "SCALAR"):
            raise RuntimeError(log[-3000:])
        tracing = "stochastic GGX" if stochastic else "mirror"
        if f"Bistro SSR tracing | {tracing}" not in log:
            raise RuntimeError("Unexpected SSR trace shader")
        prefix = "ggx-" if stochastic else ""
        rows = (Path(directory) / (prefix + "shot0-0067.ssr")).read_bytes()
        if stochastic:
            later = (Path(directory) / "ggx-shot0-0082.ssr").read_bytes()
            first = {(r[31], r[35]): r[19] for r in struct.iter_unpack("<36f", rows)}
            changes = sum(abs(first.get((r[31], r[35]), r[19]) - r[19]) > .05
                          for r in struct.iter_unpack("<36f", later))
            if changes < 32:
                raise ValueError("SSR ray confidence did not vary at a fixed viewpoint")
            print(f"GGX ray confidence changed on {changes} receivers")
    checked, changed = 0, 0
    for row in struct.iter_unpack("<36f", rows):
        if not all(map(math.isfinite, row)):
            raise ValueError("Non-finite SSR record")
        if max(abs(row[32+i] - row[20+i]) for i in range(3)) < .005:
            continue
        hidden = [max(0., sum(weights[16*i+k] * row[k] for k in range(16))) for i in range(16)]
        score = sum(weights[256+i] * hidden[i] for i in range(16))
        amount = 1 / (1 + math.exp(-max(-12., min(score, 12.))))
        for i in range(3):
            center, classic, actual = row[32+i], row[20+i], row[28+i]
            delta = (classic - center) / max(row[4], .15)
            expected = center + amount * delta
            tolerance = .005 if active[1] == "NV" else .0001
            if abs(expected - actual) > 1e-5 + tolerance * abs(delta):
                raise ValueError(f"{active[1]} disagrees with CPU: {actual} vs {expected}")
        changed += abs(row[28] - row[20]) > .0001
        checked += 1
        if checked == 512:
            break
    if checked < 32 or not changed:
        raise ValueError("No verifiable SSR inference")
    print(f"{active[1]} matched CPU on {checked} reflective receivers")


if __name__ == "__main__":
    stochastic = "--stochastic" in sys.argv[2:]
    for variant in ("scalar", "neural"):
        check(sys.argv[1], variant, load_weights(stochastic), stochastic)
