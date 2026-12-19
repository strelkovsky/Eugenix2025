"""Exercise cloud shadows in the air with a fixed camera and exposure."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from PerformanceTuning import environment


def capture(exe, folder, view, rays, clouds="scattered", haze=1, frames=(44,)):
    env = environment("performance", lighting="pbr", ibl="off", sky="physical", clouds=clouds,
                      god_rays=rays, volumetrics=view, exposure="manual", aa="fxaa", motion_blur="off",
                      dof="off", grade="off", ao="ssao", ssgi="off", ssr="off", contacts="off", bloom="classic")
    env.update(EUGENIX_BISTRO_CAMERA="saved", EUGENIX_BISTRO_CAMERA_DIR=str(folder),
               EUGENIX_BISTRO_HAZE=str(haze))
    target = folder / f"{view}-{rays}-{clouds}-{haze}"
    capture_frames(exe, target, env, frames, frames[-1] + 8)
    result = []
    for frame in frames:
        w, h, rgb = pixels(target, frame)
        if (w, h) != (1920, 1080) or len(rgb) != 3 * w * h:
            raise RuntimeError(f"Incomplete capture {target} at frame {frame}")
        result.append(rgb)
    return result


def changes(a, b, top, bottom):
    return sum(abs(a[i] - b[i]) > 4 for i in range(3 * 1920 * top, 3 * 1920 * bottom, 33))


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="BistroGodRays") as tmp:
        folder = Path(tmp)
        (folder / "bistro.camera").write_text("BistroCamera 1\n-13 7 -11 90 30\n", encoding="ascii")
        exe = sys.argv[1]
        baseline, = capture(exe, folder, "transmittance", "off")
        active, = capture(exe, folder, "transmittance", "on")
        empty, = capture(exe, folder, "scatter", "on", haze=0)
        fixed, repeat = capture(exe, folder, "scatter", "on", clouds="off", frames=(44, 224))
        start, end = capture(exe, folder, "scatter", "on", frames=(44, 224))

    # Additional aerial perspective must stop at foreground walls.
    sky = changes(baseline, active, 0, 360)
    # The gap between the houses extends to the bottom of the frame.
    # Measure only the right facade, away from its silhouette.
    walls = sum(abs(baseline[i] - active[i]) > 4
                for y in range(740, 1060, 2) for i in range(3 * (y * 1920 + 1050), 3 * (y * 1920 + 1880), 9))
    still = changes(fixed, repeat, 0, 1080)
    drift = changes(start, end, 0, 870)
    print("Sky, walls, still, drift, vacuum", sky, walls, still, drift, max(empty))
    if sky < 1000 or walls > 100 or max(empty) > 1:
        raise RuntimeError("Unexpected transmission, foreground leak or scattering in vacuum")
    if still > 30 or drift < 500:
        raise RuntimeError("Expected cloud shadows to move only with the moving cloud field")
