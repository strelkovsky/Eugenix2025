"""Check AF, automatic TSR bias and fine detail on the dry street in Bistro."""

import math
from pathlib import Path
import re
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames
from BistroWindowTest import run_window
from PerformanceTuning import environment
from SpecularAAChecks import FRAMES, measure


def settings(af=None, bias=None):
    return environment("performance", lighting="pbr", sky="physical", weather="off", wind="off",
                       aa="taa", tsr="67", exposure="manual", motion_blur="off", dof="off",
                       anisotropy=af, mip_bias=bias)


def cycle(data, wait, press):
    press(7)
    wait(" | 600 frames ", 2)


def main(exe, base):
    log = run_window(exe, base, settings(), cycle)
    modes = re.findall(r"Bistro filtering \| AF ([\d.]+)x requested 4 \| bias (\S+) effective ([-\d.]+)", log)
    if (len(modes) != 2 or modes[0][1] != "auto" or modes[1][1:] != ("0", "0.0000") or
            abs(float(modes[0][2]) - .5 * math.log2(.67)) > .0001 or modes[0][0] != modes[1][0]):
        raise RuntimeError(f"Unexpected filter defaults or F7 did not reset the bias: {modes}")
    actual = float(modes[0][0])
    if not 1 <= actual <= 4:
        raise RuntimeError(f"Invalid device AF limit: {actual}")

    def sample(name, af, bias):
        folder = base / name
        capture_frames(exe, folder, settings(af, bias), FRAMES, 64)
        return measure(folder)

    linear = sample("linear", 1, "0")
    af = sample("anisotropic", 4, "0")
    auto = sample("automatic", 4, "auto")
    if actual >= 2 and af[1] < 1.05 * linear[1]:
        raise RuntimeError("Anisotropy did not recover detail at grazing angles")
    if auto[1] <= af[1] or abs(auto[0] - linear[0]) > 2:
        raise RuntimeError("Unexpected bias response or brightness shift")
    if auto[2] > 1.5 * linear[2] or auto[3] > 1.5 * linear[3]:
        raise RuntimeError("Excessive flicker on the pavement")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="BistroFiltering") as tmp:
        main(sys.argv[1], Path(tmp))
