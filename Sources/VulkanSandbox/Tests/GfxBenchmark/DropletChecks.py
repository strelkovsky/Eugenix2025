"""Isolate animated lens refraction from rain streaks and wet paving."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from PerformanceTuning import environment


def capture(exe, folder, weather, droplets):
    env = environment("performance", lighting="pbr", sky="night", weather=weather, droplets=droplets,
                      aa="fxaa", exposure="manual", motion_blur="off", dof="off", grade="off",
                      ao="ssao", ssgi="off", ssr="off", volumetrics="off", contacts="off", bloom="classic")
    env.update(EUGENIX_BISTRO_CAMERA="saved", EUGENIX_BISTRO_CAMERA_DIR=str(folder))
    target = folder / f"{weather}-{droplets}"
    frames = (230, 260) if weather == "rain" else (44,)
    capture_frames(exe, target, env, frames, frames[-1] + 8)
    result = []
    for frame in frames:
        w, h, rgb = pixels(target, frame)
        if (w, h) != (1920, 1080) or len(rgb) != 3 * w * h:
            raise RuntimeError(f"Incomplete capture {target} at frame {frame}")
        result.append(rgb[1::33])
    return result


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="BistroDroplets") as tmp:
        folder = Path(tmp)
        (folder / "bistro.camera").write_text("BistroCamera 1\n-9 3.6 12 -73.6 -8\n", encoding="ascii")
        clear, lens = (capture(sys.argv[1], folder, "rain", mode) for mode in ("off", "on"))
        wet, dormant = (capture(sys.argv[1], folder, "wet", mode) for mode in ("off", "on"))

    # Subtract matching rain frames before comparing the two lens masks.
    first, last = ({i for i, (a, b) in enumerate(zip(base, drops)) if abs(a - b) > 6}
                   for base, drops in zip(clear, lens))
    moved = len(first ^ last)
    after = sum(abs(a - b) > 3 for a, b in zip(wet[0], dormant[0]))
    print("Lens samples at start/end, changed, after rain", len(first), len(last), moved, after)
    if not all(.005 < len(mask) / len(clear[0]) < .2 for mask in (first, last)):
        raise RuntimeError("Expected localized refraction on a small part of the frame")
    if moved < .25 * len(first) or after > 30:
        raise RuntimeError("Expected moving drops during rain and a clean lens after rain")
