"""Check wind deformation and foliage motion vectors with a stationary Bistro camera."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from PerformanceTuning import environment


def capture(exe, folder, wind, vectors=False):
    # Exercise both the forward MRT fallback and the usual bindless deferred path.
    case = "direct:forward" if vectors else "performance"
    env = environment(case, lighting="pbr", sky="physical", weather="off", wind=wind,
                      aa="taa" if vectors else "fxaa", exposure="manual", motion_blur="off",
                      dof="off", grade="off", ao="ssao", ssgi="off", ssr="off", contacts="off",
                      volumetrics="off", bloom="classic", csm="on", local_shadows="off")
    env.update(EUGENIX_BISTRO_CAMERA="saved", EUGENIX_BISTRO_CAMERA_DIR=str(folder),
               EUGENIX_BISTRO_MOTION_VIEW="on" if vectors else "off")
    target = folder / f"{wind}-{'vectors' if vectors else 'color'}"
    frames = (44, 120)
    capture_frames(exe, target, env, frames, frames[-1] + 8)
    result = []
    for frame in frames:
        w, h, rgb = pixels(target, frame)
        if (w, h) != (1920, 1080) or len(rgb) != 3 * w * h:
            raise RuntimeError(f"Incomplete capture {target} at frame {frame}")
        result.append(rgb)
    return result


def region(left, right):
    return [3 * (1920 * y + x) for y in range(220, 840, 4) for x in range(left, right, 4)]


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="BistroWind") as tmp:
        folder = Path(tmp)
        (folder / "bistro.camera").write_text("BistroCamera 1\n-12 3 -9 -150 18\n", encoding="ascii")
        still, moving = (capture(sys.argv[1], folder, mode) for mode in ("off", "on"))
        vectors = capture(sys.argv[1], folder, "on", vectors=True)

    tree, wall = region(880, 1040), region(180, 640)
    rest, change = (sum(abs(a[i + 1] - b[i + 1]) > 8 for i in tree)
                    for a, b in (still, moving))
    print("Cypress color changes, calm and windy", rest, change)
    if rest > 20 or change < len(tree) // 5:
        raise RuntimeError("Expected animated foliage only with wind enabled")

    for rgb in vectors:
        # Invalid history is magenta. Static geometry is black even with TAA jitter.
        invalid = sum(rgb[i:i + 3] == b"\xff\0\xff" for i in tree)
        velocity = sum(max(rgb[i:i + 3]) > 4 for i in tree)
        background = sum(max(rgb[i:i + 3]) > 1 for i in wall)
        print("Moving foliage, invalid history, moving facade", velocity, invalid, background)
        if velocity < len(tree) // 3 or invalid or background:
            raise RuntimeError("Expected valid motion on foliage and zero motion on masonry")
