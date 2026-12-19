"""Compare raster sun filters without TAA, post effects or secondary lighting masking the change."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from PerformanceTuning import environment


def capture(exe, folder, shadows, radius):
    env = environment("performance", lighting="pbr", aa="fxaa", ssr="off", contacts="off",
                      ssgi="off", exposure="manual", motion_blur="off", dof="off", grade="off",
                      volumetrics="off", shadows=shadows)
    env["EUGENIX_BISTRO_PCSS_RADIUS"] = str(radius)
    capture_frames(exe, folder, env, (44,), 52)
    width, height, rgb = pixels(folder, 44)
    if (width, height) != (1920, 1080) or len(rgb) != 3 * width * height:
        raise RuntimeError("Bad PCSS capture")
    return rgb[1::3]


def patch(a, b, x, y, w, h):
    return sum(abs(a[i] - b[i]) for row in range(y, y + h)
               for i in range(row * 1920 + x, row * 1920 + x + w)) / (w * h)


def main():
    with tempfile.TemporaryDirectory(prefix="BistroPCSS") as tmp:
        exe = sys.argv[1]
        pcf = capture(exe, Path(tmp) / "pcf", "pcf", .5)
        small = capture(exe, Path(tmp) / "small", "pcss", .27)
        wide = capture(exe, Path(tmp) / "wide", "pcss", 1.25)

    # A wider sun spreads light across both sides of the distant shadow on the road.
    # The shadow touching the wheels should stay sharp. The sky has no receiver.
    road = patch(small, wide, 440, 900, 920, 160)
    wheels = patch(small, wide, 570, 795, 285, 53)
    sky = patch(small, wide, 340, 70, 60, 60)
    change = patch(pcf, small, 440, 900, 920, 160)
    print("PCSS road", road, "wheels", wheels, "sky", sky, "PCF difference", change)
    if road < .5 or road < 2 * wheels or sky > .1 or change < .2:
        raise RuntimeError("Expected variable penumbra, stable contact and unchanged sky")


if __name__ == "__main__":
    main()
