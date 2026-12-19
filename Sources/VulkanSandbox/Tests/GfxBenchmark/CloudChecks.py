"""Verify cloud coverage and wind with a fixed exposure and camera above Bistro."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from PerformanceTuning import environment


def capture(exe, folder, clouds):
    env = environment("performance", lighting="pbr", ibl="off", sky="physical", clouds=clouds, aa="fxaa",
                      exposure="manual", motion_blur="off", dof="off", grade="off", ao="ssao",
                      ssgi="off", ssr="off", volumetrics="off", contacts="off", bloom="classic")
    env.update(EUGENIX_BISTRO_CAMERA="saved", EUGENIX_BISTRO_CAMERA_DIR=str(folder))
    target = folder / clouds
    frames = (44, 224)
    capture_frames(exe, target, env, frames, 230)
    result = []
    roof = []
    for frame in frames:
        w, h, rgb = pixels(target, frame)
        if (w, h) != (1920, 1080) or len(rgb) != 3 * w * h:
            raise RuntimeError(f"Incomplete {clouds} capture at frame {frame}")
        # Sample the sky above the roofline, away from the border.
        result.append([rgb[3 * (y * w + x)] for y in range(40, 440, 4) for x in range(360, 1560, 4)])
        # Diffuse roof facing the sun. Disable IBL above so only direct light changes.
        roof.extend(rgb[3 * (y * w + x)] for y in range(680, 699) for x in range(659, 703))
    return result, sum(roof) / len(roof)


def changes(first, second):
    return sum(abs(a - b) > 5 for a, b in zip(first, second))


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="BistroClouds") as tmp:
        folder = Path(tmp)
        (folder / "bistro.camera").write_text("BistroCamera 1\n-13 7 -11 90 30\n", encoding="ascii")
        clear, sunny = capture(sys.argv[1], folder, "off")
        scattered, _ = capture(sys.argv[1], folder, "scattered")
        overcast, shaded = capture(sys.argv[1], folder, "overcast")

    still, drift = changes(*clear), changes(*scattered)
    patches, deck = changes(clear[0], scattered[0]), changes(clear[0], overcast[0])
    contrast = changes(scattered[0], overcast[0])
    print("Still, drift, scattered, overcast, difference", still, drift, patches, deck, contrast)
    print("Roof in direct sun and shade", sunny, shaded)
    if sunny - shaded < 5:
        raise RuntimeError("Expected the cloud deck to attenuate direct sunlight on the roof")
    if still > 30 or drift < 500 or min(patches, deck, contrast) < 1000:
        raise RuntimeError("Expected a static clear sky and two distinct cloud layers with wind")
