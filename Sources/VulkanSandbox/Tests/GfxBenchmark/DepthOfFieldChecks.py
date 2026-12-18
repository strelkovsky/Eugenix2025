"""Check focus, foreground coverage and defocused point lights in the first Bistro shot."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from PerformanceTuning import environment


def capture(exe, folder, aa, mode):
    env = environment("performance", lighting="pbr", sky="sunset", aa=aa, dof=mode)
    target = folder / f"{aa}-{mode}"
    capture_frames(exe, target, env, (44,), 55)
    width, height, rgb = pixels(target, 44)
    if (width, height) != (1920, 1080) or len(rgb) != 3 * width * height:
        raise RuntimeError(f"Unexpected {mode} image size")
    return rgb


def region(x, y, w, h):
    for row in range(y, y + h):
        start = 3 * (1920 * row + x)
        yield from range(start, start + 3 * w, 3)


def detail(rgb):
    # Horizontal contrast of the balcony above the restaurant.
    return sum(abs(rgb[i + 1] - rgb[i + 4]) for i in region(730, 65, 430, 225))


def check(exe, folder, aa):
    sharp, tour, close, bokeh, coc = (
        capture(exe, folder, aa, mode) for mode in ("off", "tour", "close", "bokeh", "coc"))
    edges = [detail(image) for image in (sharp, tour, close, bokeh)]
    # Foreground contrast should drop on the bollard and pavement while the balcony stays sharp.
    foreground = [sum(abs(image[i + 1] - image[i + 4]) for i in region(156, 824, 183, 242))
                  for image in (sharp, tour)]
    # Count the green pixels occupied by the bulb to the left of the balcony.
    bulbs = [sum(image[i + 1] > 170 and image[i + 1] > image[i] + 85
                 for i in region(480, 260, 85, 85)) for image in (sharp, bokeh)]
    # The left bollard is close to the camera. The distant sky is behind the focal plane.
    near = sum(coc[i] > 180 and coc[i + 2] < 60 for i in region(225, 860, 42, 34))
    far = sum(coc[i + 2] > coc[i] + 12 for i in region(340, 70, 60, 60))
    focus = sum(max(coc[i:i + 3]) < 8 for i in region(850, 300, 180, 90))
    print(aa, "detail", edges, "foreground", foreground, "green bulb", bulbs, "CoC", near, far, focus)
    if not (edges[0] > 0 and .95 < edges[1] / edges[0] < 1.05 and edges[3] < edges[2] < .85 * edges[1]):
        raise RuntimeError(f"Unexpected {aa} focus response")
    if not 0 < foreground[1] < .90 * foreground[0]:
        raise RuntimeError(f"Expected {aa} foreground blur")
    if bulbs[0] < 4 or bulbs[1] < 2 * bulbs[0] or near < 1000 or far < 3000 or focus < 15000:
        raise RuntimeError(f"Unexpected {aa} bokeh or signed CoC")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="BistroFocus") as directory:
        for mode in ("taa", "fxaa"):
            check(sys.argv[1], Path(directory), mode)
