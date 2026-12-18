"""Check the contact mask and the resulting local changes in the rendered HDR scene."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from PerformanceTuning import environment


def capture(exe, folder, mode):
    # Use the same non-jittered grid as the mask and isolate direct illumination.
    env = environment("performance", lighting="pbr", dof="off", ssr="off", aa="fxaa", contacts=mode)
    capture_frames(exe, folder, env, (44,), 55)
    return pixels(folder, 44)


def main():
    with tempfile.TemporaryDirectory(prefix="BistroContacts") as tmp:
        shots = [capture(sys.argv[1], Path(tmp) / mode, mode) for mode in ("off", "on", "mask")]

    width, height, mask = shots[2]
    count = width * height
    if any((w, h) != (width, height) or len(image) != 3 * count for w, h, image in shots):
        raise RuntimeError("Contact shadow captures have incompatible dimensions")
    if mask[::3] != mask[1::3] or mask[::3] != mask[2::3]:
        raise RuntimeError("Expected grayscale contact visibility")

    # Reject a blank mask, a missing lighting response or broad changes outside the mask.
    before, after = shots[0][2], shots[1][2]
    occluded = changed = outside = 0
    for i in range(0, len(mask), 3):
        difference = before[i + 1] - after[i + 1]
        if mask[i] < 220:
            occluded += 1
            changed += difference > 4
        elif mask[i] == 255 and abs(difference) > 8:
            outside += 1
    print(f"Contact shadows: {occluded} mask pixels, {changed} darkened, {outside} changed outside")
    if not count // 10000 < occluded < count // 4 or changed < occluded // 10 or outside > count // 100:
        raise RuntimeError("Expected localized contact shadows on the sunlit street")


if __name__ == "__main__":
    main()
