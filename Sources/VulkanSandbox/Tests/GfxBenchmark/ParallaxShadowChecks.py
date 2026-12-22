"""Verify independent POM shadows, a sunlit pavement and a control above the curb."""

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
    for count, key in enumerate("89989", 2):
        press(key)
        wait(" | 600 frames ", count)


def main(exe, base):
    env = environment("performance", lighting="pbr")
    log = run_window(exe, base, env, cycle)
    modes = re.findall(r"Bistro POM (\w+) \| (\d+) height maps \| (\d+) bakes", log)
    shadows = re.findall(r"Bistro POM shadows (\w+)", log)
    if [mode for mode, _, _ in modes] != ["on", "on", "off", "on", "on", "off"]:
        raise RuntimeError(f"Unexpected POM modes {modes}")
    if shadows != ["on", "off", "off", "off", "on", "off"]:
        raise RuntimeError(f"Unexpected self-shadowing sequence {shadows}")
    if not int(modes[0][1]) or any(maps != modes[0][1] or maps != bakes for _, maps, bakes in modes):
        raise RuntimeError(f"Missing or redundant height bakes {modes}")

    # The low camera faces sunlit paving. Keep the view ray identical in both captures.
    (base / "bistro.camera").write_text("BistroCamera 1\n-11 .8 -6.5 48 -23\n", encoding="ascii")

    def sample(case, mode):
        folder = base / (case.replace(":", "-") + "-" + mode)
        env = environment(case, lighting="pbr", sky="physical", weather="off", wind="off",
                          aa="taa", tsr="off", exposure="manual", motion_blur="off", dof="off",
                          pom="high", pom_shadows=mode)
        env.update(EUGENIX_BISTRO_CAMERA="saved", EUGENIX_BISTRO_CAMERA_DIR=str(base))
        capture_frames(exe, folder, env, (44,), 60)
        street = b"".join(pavement(folder, 44))
        width, _, rgb = pixels(folder, 44)
        return street, rgb[:3 * width * 160]

    for case in ("direct:forward", "direct:deferred"):
        before, control = sample(case, "off")
        after, reference = sample(case, "on")
        darkened = sum(a - b > 8 for a, b in zip(before, after))
        brightened = sum(b - a > 8 for a, b in zip(before, after))
        drift = sum(abs(a - b) for a, b in zip(control, reference)) / len(control)
        print(case, "pavement darker / brighter", darkened, brightened, "control MAE", drift)
        if not 100 < darkened < len(before) // 5 or brightened > darkened // 4 or drift > .25:
            raise RuntimeError(f"Missing or misplaced parallax shadows in {case}")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="BistroParallaxShadows") as tmp:
        main(sys.argv[1], Path(tmp))
