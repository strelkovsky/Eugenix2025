"""Measure highlight flicker and retained detail on wet cobblestones in the first shot."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from BistroWindowTest import run_window
from PerformanceTuning import environment


FRAMES = range(40, 57)
LEFT, TOP, WIDTH, HEIGHT = 300, 830, 1320, 250


def pavement(folder, frame):
    width, height, rgb = pixels(folder, frame)
    if (width, height) != (1920, 1080) or len(rgb) != 3 * width * height:
        raise RuntimeError(f"Incomplete frame {frame}")
    # Include the dark reflections and the lit stone. Ignore animated signs and sky.
    for y in range(TOP, TOP + HEIGHT):
        start = 3 * (width * y + LEFT)
        row = rgb[start:start + 3 * WIDTH]
        yield bytes((19595 * r + 38470 * g + 7471 * b + 32768) >> 16
                    for r, g, b in zip(row[::3], row[1::3], row[2::3]))


def measure(folder):
    previous = None
    total = contrast = jumps = delta = 0
    for frame in FRAMES:
        current = list(pavement(folder, frame))
        for y, row in enumerate(current):
            total += sum(row)
            contrast += sum(abs(a - b) for a, b in zip(row, row[1:]))
            if previous:
                changes = [abs(a - b) for a, b in zip(row, previous[y])]
                delta += sum(changes)
                jumps += sum(value > 8 for value in changes)
        previous = current

    brightness = total / (len(FRAMES) * HEIGHT * WIDTH)
    contrast /= len(FRAMES) * HEIGHT * (WIDTH - 1)
    delta /= (len(FRAMES) - 1) * HEIGHT * WIDTH
    print(folder.name, "brightness", brightness, "contrast", contrast, "flicker", delta, "jumps", jumps)
    return brightness, contrast, delta, jumps


def cycle(data, wait, press):
    if "Bistro specular AA filtered" not in data:
        raise RuntimeError("Expected filtered normals by default for PBR")
    for mode in ("classic", "off", "filtered"):
        press("PageDown")
        wait("Bistro specular AA " + mode, 2 if mode == "filtered" else 1)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="BistroSpecularAA") as tmp:
        base = Path(tmp)
        env = environment("performance", lighting="pbr", sky="physical", weather="wet", wind="off",
                          aa="taa", tsr="67", exposure="manual", motion_blur="off", dof="off")
        run_window(sys.argv[1], base, env, cycle)
        for mode in ("classic", "filtered"):
            env["EUGENIX_BISTRO_SPECULAR_AA"] = mode
            capture_frames(sys.argv[1], base / mode, env, FRAMES, 64)
        before, after = (measure(base / mode) for mode in ("classic", "filtered"))
        if abs(after[0] - before[0]) > 2 or after[1] < .90 * before[1]:
            raise RuntimeError("Excessive change in pavement brightness or loss of detail")
        if after[2] >= before[2] or after[3] >= .90 * before[3]:
            raise RuntimeError("Insufficient highlight flicker reduction")
