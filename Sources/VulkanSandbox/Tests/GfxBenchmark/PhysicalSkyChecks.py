"""Check the sky gradient, the solar disc and a change of sun position above Bistro."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from PerformanceTuning import environment


def capture(exe, folder, mode):
    env = environment("performance", lighting="pbr", dof="off", volumetrics="off", aa="fxaa", sky=mode,
                      exposure="manual", bloom="classic", grade="off")
    env.update(EUGENIX_BISTRO_CAMERA="saved", EUGENIX_BISTRO_CAMERA_DIR=str(folder))
    target = folder / mode
    capture_frames(exe, target, env, (44,), 55)
    w, h, data = pixels(target, 44)
    if len(data) != 3 * w * h:
        raise RuntimeError(f"Incomplete {mode} capture")

    def patch(x, y):
        cx, cy = int(w * x), int(h * y)
        offsets = [3 * ((cy + j) * w + cx + i) for j in range(-2, 3) for i in range(-2, 3)]
        return tuple(sum(data[k + c] for k in offsets) / len(offsets) for c in range(3))

    return patch(.5, .5), patch(.5, .45), patch(.28, .30)


def main():
    with tempfile.TemporaryDirectory(prefix="BistroSky") as tmp:
        folder = Path(tmp)
        # Aim at the original daytime sun with no jitter, local fog or user bookmark.
        (folder / "bistro.camera").write_text("BistroCamera 1\n-13 7 -11 90 51.34\n", encoding="ascii")
        classic, day, sunset = (capture(sys.argv[1], folder, mode) for mode in ("classic", "physical", "sunset"))

    disc, halo, blue = day
    if min(disc) < 200 or sum(disc) <= sum(halo) + 15:
        raise RuntimeError(f"Missing or oversized solar disc {day}")
    if blue[2] <= blue[0] + 10 or sum(abs(a - b) for a, b in zip(blue, classic[2])) < 12:
        raise RuntimeError(f"Unexpected sky away from the sun {day}, classic {classic}")
    if sum(sunset[0]) >= sum(disc) - 60:
        raise RuntimeError(f"Sun still at daytime position {sunset}")
    print("Sky patches", classic, day, sunset)


if __name__ == "__main__":
    main()
