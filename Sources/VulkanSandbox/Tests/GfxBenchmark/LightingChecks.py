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
        keys = ("I", "I", "B", "B", 2)
    for count, key in enumerate(keys, 2):
        press(key)
        wait(" | 600 frames ", count)


def main():
    with tempfile.TemporaryDirectory(prefix="BistroLighting") as folder:
        log = run_window(sys.argv[1], Path(folder), environment("performance"), toggle)

    modes = re.findall(r"Bistro lighting model (\w+) \| (\d+) probe levels", log)
    counts = re.findall(r"600 frames .*? \| (\d+) triangles", log)
    bakes = re.findall(r"Bistro IBL (on|off) \| convolutions (\d+) \| LUT builds (\d+)", log)
    if "Bistro IBL unavailable" in log:
        expected = ["pbr", "legacy", "pbr"]
        history = [("off", "0", "0")] * 3
    else:
        expected = ["pbr", "pbr", "pbr", "legacy", "pbr", "pbr"]
        # I changes only the shader branch. B replaces the captured lighting. F2 reuses both maps.
        history = [("on", "1", "1"), ("off", "1", "1"), ("on", "1", "1"),
                   ("off", "1", "1"), ("on", "2", "1"), ("on", "2", "1")]
    if ([mode for mode, _ in modes] != expected or bakes != history or
            len({levels for _, levels in modes}) != 1 or modes[0][1] not in ("1", "10") or
            len(counts) != len(expected) or len(set(counts)) != 1 or int(counts[0]) == 0):
        raise RuntimeError(f"Unexpected lighting tours {modes}, IBL {bakes}, triangle counts {counts}")
    print(modes, bakes, counts)


if __name__ == "__main__":
    main()
