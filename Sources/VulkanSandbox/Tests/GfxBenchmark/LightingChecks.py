"""Switch the Bistro BRDF twice and verify complete tours without changing the scene."""

from pathlib import Path
import re
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroWindowTest import run_window
from PerformanceTuning import environment


def toggle(data, wait, press):
    for count in (2, 3):
        press("B")
        wait(" | 600 frames ", count)


def main():
    with tempfile.TemporaryDirectory(prefix="BistroLighting") as folder:
        log = run_window(sys.argv[1], Path(folder), environment("performance"), toggle)

    modes = re.findall(r"Bistro lighting model (\w+) \| (\d+) probe levels", log)
    counts = re.findall(r"600 frames .*? \| (\d+) triangles", log)
    if ([mode for mode, _ in modes] != ["pbr", "legacy", "pbr"] or
            len({levels for _, levels in modes}) != 1 or modes[0][1] not in ("1", "10") or
            len(counts) != 3 or len(set(counts)) != 1 or int(counts[0]) == 0):
        raise RuntimeError(f"Unexpected lighting tours {modes}, triangle counts {counts}")
    print(modes, counts)


if __name__ == "__main__":
    main()
