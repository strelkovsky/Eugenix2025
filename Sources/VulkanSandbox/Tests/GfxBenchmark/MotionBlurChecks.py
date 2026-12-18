"""Motion blur should integrate camera and object motion, never invalid or stationary history."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from PerformanceTuning import environment


def capture(exe, folder, aa, mode):
    sphere = aa == "taa"
    env = environment("performance", lighting="pbr", sky="sunset", aa=aa,
                      dof="off" if sphere else "tour", motion_blur=mode)
    env["EUGENIX_BISTRO_MOTION_TEST"] = "on" if sphere else "off"
    target = folder / f"{aa}-{mode}"
    frames = (0, 1, 44, 90, 210, 211)
    capture_frames(exe, target, env, frames, 218)
    images = {}
    for frame in frames:
        width, height, rgb = pixels(target, frame)
        if (width, height) != (1920, 1080) or len(rgb) != 3 * width * height:
            raise RuntimeError(f"Unexpected {aa} {mode} image at frame {frame}")
        images[frame] = rgb
    return images


def difference(a, b):
    # Subsample to avoid image-processing dependencies in the CTest runner.
    return sum(abs(x - y) for x, y in zip(a[::31], b[::31])) / len(a[::31])


def stripes(image):
    return sum(abs(image[i] - image[i + 3]) for y in range(494, 572)
               for i in range(3 * (1920 * y + 920), 3 * (1920 * y + 1030), 3))


def check(exe, folder, aa):
    reference = capture(exe, folder, aa, "off")
    modes = ("short", "cinema", "long") if aa == "taa" else ("cinema",)
    contrast = [stripes(reference[1])]
    for mode in modes:
        current = capture(exe, folder, aa, mode)
        cuts = max(difference(current[i], reference[i]) for i in (0, 210))
        # During warmup the camera is fixed and only the sphere moves. The lower pavement stays still.
        still = max(difference(current[i][-1920 * 270 * 3:], reference[i][-1920 * 270 * 3:])
                    for i in (1, 44))
        camera = min(difference(current[i][-1920 * 270 * 3:], reference[i][-1920 * 270 * 3:])
                     for i in (90, 211))
        print(aa, mode, "cuts", cuts, "still", still, "camera", camera)
        if cuts > .05 or still > .05 or camera < .05:
            raise RuntimeError(f"Unexpected motion blur at rest, camera cut or camera movement ({aa}, {mode})")
        contrast.append(stripes(current[1]))
    if aa == "taa":
        print("Moving sphere stripe contrast", contrast)
        sharp, short, cinema, long = contrast
        if not (sharp > 0 and short > cinema > long and cinema < .9 * sharp and long < .4 * sharp):
            raise RuntimeError("Unexpected shutter response on the moving sphere")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="BistroMotionBlur") as directory:
        for aa in ("taa", "fxaa"):
            check(sys.argv[1], Path(directory), aa)
