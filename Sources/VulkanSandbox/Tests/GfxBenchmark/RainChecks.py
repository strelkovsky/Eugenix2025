"""Compare exposed paving and moving rain at a frozen Bistro camera pose."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from PerformanceTuning import environment


def capture(exe, folder, weather):
    env = environment("performance", lighting="pbr", sky="night", weather=weather, aa="fxaa",
                      exposure="manual", motion_blur="off", dof="off", grade="off", ao="ssao",
                      ssgi="off", ssr="off", volumetrics="off", contacts="off", bloom="classic")
    env.update(EUGENIX_BISTRO_CAMERA="saved", EUGENIX_BISTRO_CAMERA_DIR=str(folder))
    target = folder / weather
    # By frame 230 the street is saturated. Subsequent changes must come from animation.
    frames = (230, 242)
    capture_frames(exe, target, env, frames, 246)
    result = []
    for frame in frames:
        width, height, rgb = pixels(target, frame)
        if (width, height) != (1920, 1080) or len(rgb) != 3 * width * height:
            raise RuntimeError(f"Bad {weather} capture at frame {frame}")
        result.append(rgb)
    return result


def changes(first, second, top, bottom):
    return sum(abs(first[i] - second[i]) > 8 for i in range(top * 5760, bottom * 5760, 3 * 11))


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="BistroRain") as tmp:
        folder = Path(tmp)
        (folder / "bistro.camera").write_text("BistroCamera 1\n-9 3.6 12 -73.6 -8\n", encoding="ascii")
        dry, wet, rain = (capture(sys.argv[1], folder, mode) for mode in ("off", "wet", "rain"))

    paving = changes(dry[0], wet[0], 780, 1080)
    static = changes(*wet, 0, 1080)
    streaks = changes(*rain, 0, 550)
    ripples = changes(*rain, 780, 1080)
    print("Paving, still, streaks, wet ground", paving, static, streaks, ripples)
    if paving < 500 or static > 50 or min(streaks, ripples) < 100:
        raise RuntimeError("Expected wet paving, stationary reflections after rain and animated rainfall")
