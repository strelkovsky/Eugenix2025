"""Check actual velocity pixels with the optional Vulkan SDK screenshot layer."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from PerformanceTuning import environment


def check(folder):
    # The tour starts with 60 stationary warm-up frames. Only the test sphere moves.
    for frame in (0, 210):
        w, h, data = pixels(folder, frame)
        if data != b"\xff\x00\xff" * (w * h):
            raise RuntimeError(f"Previous projection was valid at camera cut {frame}")
    for frame in (1, 44, 59, 61, 211):
        w, h, data = pixels(folder, frame)
        if len(data) != 3 * w * h:
            raise RuntimeError("Incomplete velocity screenshot")

        def rgb(x, y):
            i = 3 * (int(y * h) * w + int(x * w))
            return data[i:i + 3]

        # Sample well inside the image, away from disoccluded screen borders.
        background = [rgb(x / 20, y / 20) for x in range(2, 8) for y in range(2, 18)]
        moving = sum(p != b"\0\0\0" for p in background)
        if (frame < 60 and moving) or (frame > 60 and moving < len(background) // 2):
            raise RuntimeError(f"Unexpected background motion at {frame}: {moving} samples")
        if frame in (1, 211):
            r, g, b = rgb(.5, .5)
            if r <= b or g == 0:
                raise RuntimeError(f"Sphere should travel right and up at {frame}")
        if frame == 59:
            # At the end of warm-up the sphere has reversed its horizontal direction.
            r, _, b = rgb(.5 + .43 * h / w, .55)
            if b <= r:
                raise RuntimeError("Expected leftward object motion")
    print("Verified camera cuts, stationary background, camera and independent object motion")


def main():
    with tempfile.TemporaryDirectory(prefix="BistroMotion") as tmp:
        env = environment("performance", aa="taa")
        env.update(EUGENIX_BISTRO_MOTION_VIEW="on", EUGENIX_BISTRO_MOTION_TEST="on")
        capture_frames(sys.argv[1], Path(tmp), env, (0, 1, 44, 59, 61, 210, 211), 225)
        check(Path(tmp))


if __name__ == "__main__":
    main()
