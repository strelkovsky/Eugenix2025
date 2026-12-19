"""Check the night sky, warm cafe windows and street-lamp shadows on the Bistro tour."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from PerformanceTuning import environment


def capture(exe, folder, sky, shadows):
    env = environment("performance", lighting="pbr", sky=sky, local_shadows=shadows, aa="fxaa",
                      exposure="manual", motion_blur="off", dof="off", grade="off",
                      ssgi="off", ssr="off", bloom="classic", volumetrics="off")
    target = folder / (sky + shadows)
    capture_frames(exe, target, env, (44,), 52)
    width, height, rgb = pixels(target, 44)
    if (width, height) != (1920, 1080) or len(rgb) != 3 * width * height:
        raise RuntimeError("Bad night lighting capture")
    return rgb


def patch(rgb, x, y, w, h):
    for j in range(y, y + h, 2):
        for i in range(x, x + w, 2):
            start = 3 * (1920 * j + i)
            yield rgb[start:start + 3]


def average(pixels):
    return tuple(sum(values) / len(values) for values in zip(*pixels))


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="BistroNight") as tmp:
        day = capture(sys.argv[1], Path(tmp), "physical", "on")
        night = capture(sys.argv[1], Path(tmp), "night", "on")
        unshadowed = capture(sys.argv[1], Path(tmp), "night", "off")

    # The upper-left opening between the buildings sees only sky.
    sky = (240, 32, 180, 95)
    sunlight = average(patch(day, *sky))
    r, g, b = average(patch(night, *sky))
    print("Sky day/night", sunlight, (r, g, b))
    if r + g + b > .65 * sum(sunlight) or b < r + 20 or b < 30:
        raise RuntimeError("Expected a darker blue sky at night")

    # The shopfront below the right awning should remain visibly lit.
    window = (1100, 572, 220, 95)
    warm = [r for r, g, b in patch(night, *window) if r > 110 and r > b + 60]
    print("Warm window samples", len(warm))
    if len(warm) < 400:
        raise RuntimeError("Expected warm window emission")

    # This wall is outside all six cafe lights. Only the street lamps can cast shadows here.
    wall = (1590, 426, 295, 245)
    changes = sum(a[0] > b[0] + 8 for a, b in zip(patch(unshadowed, *wall), patch(night, *wall)))
    print("Street shadow samples", changes)
    if changes < 100:
        raise RuntimeError("Expected additional shadow casters outside the cafe")
