"""Compare the bloom and lens response around a street lamp in the unjittered Bistro view."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from PerformanceTuning import environment


def capture(exe, folder, mode):
    env = environment("performance", lighting="pbr", dof="off", sky="sunset", aa="fxaa",
                      exposure="auto", bloom=mode, grade="off")
    capture_frames(exe, folder, env, (44,), 55)
    width, height, rgb = pixels(folder, 44)
    if (width, height) != (1920, 1080) or len(rgb) != 3 * width * height:
        raise RuntimeError(f"Unexpected {mode} capture size")
    return rgb


def difference(a, b, rect):
    x0, y0, x1, y1 = rect
    error = 0
    for y in range(y0, y1):
        for i in range(3 * (y * 1920 + x0), 3 * (y * 1920 + x1)):
            error += abs(a[i] - b[i])
    return error / (3 * (x1 - x0) * (y1 - y0))


def main():
    with tempfile.TemporaryDirectory(prefix="BistroBloom") as tmp:
        classic, advanced, lens = (capture(sys.argv[1], Path(tmp) / mode, mode)
                                   for mode in ("classic", "advanced", "lens"))

    # Two patches at a similar distance from the right lamp, one along the streak and one above.
    side = (1310, 284, 1340, 304)
    above = (1370, 210, 1390, 240)
    pavement = (0, 920, 300, 1080)
    glow = difference(classic, advanced, above)
    streak = difference(advanced, lens, side)
    vertical = difference(advanced, lens, above)
    dark = difference(advanced, lens, pavement)
    print("Bloom and lens deltas", glow, streak, vertical, dark)
    if glow < 1 or streak < 1 or streak < 2 * vertical or dark > .5:
        raise RuntimeError("Expected diffuse bloom, a horizontal streak and stable dark pavement")


if __name__ == "__main__":
    main()
