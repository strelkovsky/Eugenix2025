"""Check Bistro relief strength, unchanged background and reuse of the height maps."""

from pathlib import Path
import re
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from BistroWindowTest import run_window
from PerformanceTuning import environment
from SpecularAAChecks import pavement


def cycle(data, wait, press):
    for count in (2, 3):
        press("9")
        wait(" | 600 frames ", count)


def difference(before, after):
    return sum(abs(a - b) for a, b in zip(before, after)) / len(before)


def main(exe, base):
    env = environment("performance", lighting="pbr", sky="physical", weather="off", wind="off",
                      aa="taa", tsr="67", exposure="manual", motion_blur="off", dof="off")
    log = run_window(exe, base, env, cycle)
    modes = re.findall(r"Bistro POM (\w+) \| (\d+) height maps \| (\d+) bakes", log)
    if [mode for mode, _, _ in modes] != ["on", "off", "on"]:
        raise RuntimeError(f"Unexpected POM toggle sequence {modes}")
    if not int(modes[0][1]) or any(maps != modes[0][1] or maps != bakes for _, maps, bakes in modes):
        raise RuntimeError(f"Missing or redundant height bakes {modes}")

    def sample(mode):
        folder = base / mode
        env["EUGENIX_BISTRO_POM"] = mode
        capture_frames(exe, folder, env, (44,), 60)
        street = b"".join(pavement(folder, 44))
        width, _, rgb = pixels(folder, 44)
        # Keep a reference on the central facade above the street.
        facade = b"".join(rgb[3*(width*y + 640):3*(width*y + 1150)] for y in range(190, 600))
        return street, facade

    flat, reference = sample("off")
    changes = []
    for mode in ("low", "on", "high"):
        street, facade = sample(mode)
        changes.append(difference(flat, street))
        if difference(reference, facade) > .25:
            raise RuntimeError(f"Relief leaked onto the reference facade in mode {mode}")
    print("Pavement difference for low/on/high", changes)
    if not .1 < changes[0] < changes[1] < changes[2] < 15:
        raise RuntimeError("Missing or excessive view-dependent texture displacement")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="BistroParallax") as tmp:
        main(sys.argv[1], Path(tmp))
