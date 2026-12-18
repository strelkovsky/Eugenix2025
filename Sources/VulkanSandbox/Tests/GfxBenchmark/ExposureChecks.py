"""Verify exposure history, asymmetric adaptation and the manual bypass on the Bistro tour."""

import math
from pathlib import Path
import re
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroWindowTest import run_window
from PerformanceTuning import environment


def toggle(data, wait, press):
    if "Bistro auto exposure unavailable" in data:
        sys.exit(77)
    for count, key in enumerate(("\b", "Y", "\b"), 2):
        press(key)
        wait(" | 600 frames ", count)


def check_history(rows):
    if [int(row[0]) for row in rows] != list(range(660)):
        raise RuntimeError("Missing or stale exposure samples across the two frame slots")
    previous = None
    directions = set()
    for frame, ev, target, log_luma in rows:
        ev, target, log_luma = map(float, (ev, target, log_luma))
        if not all(map(math.isfinite, (ev, target, log_luma))) or not -1.5 <= ev <= 2.5:
            raise RuntimeError(f"Invalid exposure at {frame}: {ev}, {target}, {log_luma}")
        expected = min(2.5, max(-1.5, .75 * (math.log2(.09) - log_luma)))
        if abs(target - expected) > .0001:
            raise RuntimeError(f"Unexpected target at {frame}: {target} vs {expected}")
        if previous is not None:
            rate = 1.5 if target > previous else 4.0
            if abs(target - previous) > .01:
                directions.add(rate)
            expected = target + (previous - target) * math.exp(-rate / 60)
        if abs(ev - expected) > .0001:
            raise RuntimeError(f"Unexpected adaptation at {frame}: {ev} vs {expected}")
        previous = ev
    if len(directions) != 2:
        raise RuntimeError("Tour did not exercise both adaptation rates")


def main():
    with tempfile.TemporaryDirectory(prefix="BistroExposure") as folder:
        env = environment("performance", lighting="pbr", aa="taa", exposure="trace")
        log = run_window(sys.argv[1], Path(folder), env, toggle)

    modes = re.findall(r"Bistro exposure (\w+) ", log)
    aa = re.findall(r"Bistro AA (\w+) ", log)
    if modes != ["auto", "manual", "manual", "auto"] or aa != ["taa", "taa", "fxaa", "fxaa"]:
        raise RuntimeError(f"Unexpected exposure and AA modes {modes} {aa}")
    samples = re.findall(r"Bistro meter (\d+) \| EV (\S+) \| target (\S+) \| logL (\S+)", log)
    if len(samples) != 1320 or log.count(" | Auto exposure ") != 2:
        raise RuntimeError("Expected two metered tours and two manual tours")
    check_history(samples[:660])
    check_history(samples[660:])
    print("Both adaptation rates verified on TAA and FXAA, including camera cuts")


if __name__ == "__main__":
    main()
