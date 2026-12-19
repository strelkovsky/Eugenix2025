"""Exercise the diffuse bounce, disocclusion reset and sky rejection on the Bistro tour."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from PerformanceTuning import environment


def capture(exe, folder, mode):
    # Fix exposure and sampling so frame 0 after a cut matches the spatial filter exactly.
    env = environment("performance", lighting="pbr", sky="physical", aa="fxaa", ssr="off",
                      temporal_ssr="off", exposure="manual", dof="off", motion_blur="off",
                      grade="off", ssgi=mode)
    target = folder / mode
    frames = (0, 44, 210, 230)
    capture_frames(exe, target, env, frames, 237)
    images = {}
    for frame in frames:
        width, height, rgb = pixels(target, frame)
        if (width, height) != (1920, 1080) or len(rgb) != 3 * width * height:
            raise RuntimeError(f"Bad SSGI screenshot {mode} at {frame}")
        images[frame] = rgb
    return images


def difference(a, b):
    # Sample all channels with a stride coprime to the pixel size.
    return sum(abs(x - y) for x, y in zip(a[::31], b[::31])) / len(a[::31])


def check(exe, folder):
    off, spatial, temporal, bounce = (capture(exe, folder, mode)
                                      for mode in ("off", "spatial", "temporal", "bounce"))
    cuts = max(difference(spatial[i], temporal[i]) for i in (0, 210))
    history = min(difference(spatial[i], temporal[i]) for i in (44, 230))
    gain = sum(y - x for x, y in zip(off[44][::31], temporal[44][::31])) / len(off[44][::31])
    # The patch above the left roof is clear sky. The scooter and facades should pick up colored light.
    sky = max(bounce[44][3 * (1920 * y + x) + c]
              for y in range(70, 130) for x in range(340, 400) for c in range(3))
    colored = sum(max(bounce[44][i:i + 3]) - min(bounce[44][i:i + 3]) > 12
                  for i in range(0, len(bounce[44]), 51))
    print("SSGI cuts", cuts, "history", history, "gain", gain, "sky", sky, "colored", colored)
    if cuts > .05 or history < .025 or gain < .1 or sky > 1 or colored < 300:
        raise RuntimeError("Unexpected diffuse bounce, sky lighting or camera cut")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="BistroSSGI") as directory:
        check(sys.argv[1], Path(directory))
