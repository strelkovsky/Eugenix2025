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


def load_weights():
    text = Path(__file__).with_name("SSRWeights.h").read_text(encoding="ascii")
    words = [int(x, 16) for x in re.findall(r"0x([0-9a-f]{8})u", text)]
    return struct.unpack("<272e", struct.pack("<136I", *words))


def check(exe, mode, weights):
    env = environment("performance", lighting="pbr", ibl="on", ssr="on", temporal_ssr="on")
    with tempfile.TemporaryDirectory(prefix="SSR-") as directory:
        env.update(EUGENIX_BISTRO_SSR_DENOISER=mode, EUGENIX_BISTRO_SSR_DATA=directory)
        app = subprocess.run([exe, "81", "--frames", "72"], env=env, text=True, errors="replace",
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        log = app.stdout
        if app.returncode or any(s in log for s in ("[Error]", "VUID-", "SYNC-HAZARD", "ERROR VALIDATION")):
            raise RuntimeError(log[-3500:])
        if "Bistro SSR unavailable" in log:
            sys.exit(77)
        active = re.search(r"Bistro SSR denoiser [|] (NV|SCALAR) ", log)
        if not active or (mode == "scalar" and active[1] != "SCALAR"):
            raise RuntimeError(log[-3000:])
        rows = (Path(directory) / "shot0-0067.ssr").read_bytes()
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
    for variant in ("scalar", "neural"):
        check(sys.argv[1], variant, load_weights())
