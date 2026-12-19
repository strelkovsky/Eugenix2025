"""Check local shadow occlusion, retained light and unaffected pixels at the cafe."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from PerformanceTuning import environment


def capture(exe, folder, mode):
    env = environment("performance", lighting="pbr", sky="sunset", aa="fxaa", ssr="off",
                      contacts="off", ssgi="off", exposure="manual", motion_blur="off",
                      dof="off", grade="off", volumetrics="off", local_shadows=mode)
    frames = (44, 307, 435)
    capture_frames(exe, folder, env, frames, 440)
    result = []
    for frame in frames:
        width, height, rgb = pixels(folder, frame)
        if (width, height) != (1920, 1080) or len(rgb) != 3 * width * height:
            raise RuntimeError(f"Bad local shadow capture at {frame}")
        result.append(rgb)
    return result


def compare(off, on, view):
    # The diagnostic image is independent of the BRDF. Check for loss of warm
    # light in occluded regions and preservation of the illuminated facade.
    blocked = darker = lit = retained = outside = changed = 0
    for i in range(0, len(view), 3 * 13):
        r, g, b = view[i:i + 3]
        delta = off[i] - on[i]
        if b > 2 * r and b > 80:
            blocked += 1
            darker += delta > 10
        elif r > 2 * b and r > 100:
            lit += 1
            retained += on[i] > 100 and abs(delta) < 8
        elif max(r, g, b) < 40:
            outside += 1
            changed += abs(delta) > 10
    print("Blocked/darker", blocked, darker, "lit/retained", lit, retained, "outside/changed", outside, changed)
    if min(blocked, lit, outside) < 500 or min(darker, retained) < 50 or changed > outside // 20:
        raise RuntimeError("Expected localized shadows and retained lamp lighting")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="BistroLocalShadows") as tmp:
        captures = [capture(sys.argv[1], Path(tmp) / mode, mode) for mode in ("off", "on", "view")]
        for shots in zip(*captures):
            compare(*shots)
