"""Check three sun cascades and localized changes on both sides of a camera cut."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from PerformanceTuning import environment


def capture(exe, folder, mode):
    env = environment("performance", lighting="pbr", aa="fxaa", ssr="off", contacts="off",
                      ssgi="off", exposure="manual", motion_blur="off", dof="off", grade="off",
                      volumetrics="off", shadows="pcss", csm=mode)
    frames = (44, 210, 307)
    capture_frames(exe, folder, env, frames, 313)
    result = []
    for frame in frames:
        width, height, rgb = pixels(folder, frame)
        if (width, height) != (1920, 1080) or len(rgb) != 3 * width * height:
            raise RuntimeError(f"Bad CSM capture at {frame}")
        result.append(rgb)
    return result


def compare(single, cascaded, view):
    # The diagnostic tint encodes the same depth weights as the lighting pass.
    # Sample the interiors of the three ranges and exclude the black sky.
    # The swapchain encodes linear shader output as sRGB. Undo that conversion
    # before comparing channel ratios to the tints in BistroPost.frag.
    linear = [v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4
              for v in (i / 255 for i in range(256))]
    counts = [0, 0, 0]
    changes = [0, 0, 0]
    blend = 0
    for i in range(0, len(view), 3 * 17):
        r, g, b = (linear[v] for v in view[i:i + 3])
        if g > 2 * r and g > 1.6 * b:
            level = 0
        elif r > 1.35 * g and g > 3 * b:
            level = 1
        elif b > 1.8 * g and b > 3 * r:
            level = 2
        else:
            blend += max(r, g, b) > linear[50]
            continue
        counts[level] += 1
        changes[level] += abs(single[i + 1] - cascaded[i + 1]) > 5
    print("CSM samples", counts, "changed", changes, "mixed", blend)
    if min(counts) < 100 or blend < 100 or min(changes[:2]) < 20 or changes[2] > counts[2] // 100:
        raise RuntimeError("Expected three populated cascades, overlap and localized shadow changes")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="BistroCSM") as tmp:
        captures = [capture(sys.argv[1], Path(tmp) / mode, mode) for mode in ("off", "on", "view")]
        for shots in zip(*captures):
            compare(*shots)
