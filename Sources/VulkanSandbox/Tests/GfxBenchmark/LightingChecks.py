"""Check Bistro lighting toggles, filtered probe reuse and scene-independent BRDF integration."""

from pathlib import Path
import re
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroWindowTest import run_window
from PerformanceTuning import environment


def toggle(data, wait, press):
    if "Bistro IBL unavailable" in data:
        keys = ("B", "B")
    else:
        keys = ("R", "R", "R", "I", "I", "B", "B", 2)
    for count, key in enumerate(keys, 2):
        press(key)
        wait(" | 600 frames ", count)


def main():
    with tempfile.TemporaryDirectory(prefix="BistroLighting") as folder:
        log = run_window(sys.argv[1], Path(folder), environment("performance"), toggle)

    modes = re.findall(r"Bistro lighting model (\w+) \| (\d+) probe levels", log)
    counts = re.findall(r"600 frames .*? \| (\d+) triangles", log)
    bakes = re.findall(r"Bistro IBL (on|off) \| convolutions (\d+) \| LUT builds (\d+)", log)
    captures = re.findall(r"Bistro probes (\w+) \| local captures (\d+)", log)
    if "Bistro IBL unavailable" in log:
        expected = ["pbr", "legacy", "pbr"]
        history = [("off", "0", "0")] * 3
        probes = [("global", "0")] * 3
    else:
        expected = ["pbr"] * 6 + ["legacy", "pbr", "pbr"]
        # R and I keep cached maps. B invalidates captures but not the LUT. F2 reuses everything.
        history = [("on", "1", "1")] * 4 + [("off", "1", "1"), ("on", "1", "1"),
                                              ("off", "1", "1"), ("on", "2", "1"), ("on", "2", "1")]
        probes = [("corrected", "2"), ("global", "2"), ("local", "2"), ("corrected", "2"),
                  ("global", "2"), ("corrected", "2"), ("global", "2"), ("corrected", "4"),
                  ("corrected", "4")]
    if ([mode for mode, _ in modes] != expected or bakes != history or captures != probes or
            len({levels for _, levels in modes}) != 1 or modes[0][1] not in ("1", "10") or
            len(counts) != len(expected) or len(set(counts)) != 1 or int(counts[0]) == 0):
        raise RuntimeError(f"Unexpected lighting tours {modes}, IBL {bakes}, probes {captures}, counts {counts}")
    print(modes, bakes, captures, counts)


if __name__ == "__main__":
    main()
