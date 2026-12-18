"""Check the Bistro grading LUT against bypass, warm and monochrome reference properties."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from PerformanceTuning import environment


def capture(exe, folder, aa, grade):
    env = environment("performance", lighting="pbr", dof="off", sky="physical", aa=aa, grade=grade)
    target = folder / f"{aa}-{grade}"
    capture_frames(exe, target, env, (44,), 55)
    width, height, rgb = pixels(target, 44)
    if len(rgb) != 3 * width * height or max(rgb) < 150:
        raise RuntimeError(f"Invalid {grade} capture")
    # Sample the entire image, avoiding a dependency on an image-processing library.
    return rgb[0::51], rgb[1::51], rgb[2::51]


def difference(a, b):
    return sum(abs(x - y) for x, y in zip(a, b)) / len(a)


def check(exe, folder, aa):
    reference, neutral, cinema, golden, noir = (
        capture(exe, folder, aa, mode) for mode in ("off", "neutral", "cinema", "golden", "noir"))
    identity = max(difference(a, b) for a, b in zip(reference, neutral))
    contrast = sum(difference(a, b) for a, b in zip(reference, cinema)) / 3
    warm = [sum(a) / len(a) - sum(b) / len(b) for a, b in zip(golden, reference)]
    chroma = max(difference(noir[0], channel) for channel in noir[1:])
    print(aa, "neutral error", identity, "cinema delta", contrast, "golden shifts", warm, "noir chroma", chroma)
    if identity > .1 or contrast < 1 or warm[0] < 2 or warm[2] > -2 or chroma > .5:
        raise RuntimeError(f"Unexpected {aa} grading response")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="BistroGrading") as directory:
        for mode in ("taa", "fxaa"):
            check(sys.argv[1], Path(directory), mode)
