"""Temporal stability at a fixed camera and reconstruction behind a moving occluder."""

import math
from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from PerformanceTuning import environment


def luma(rgb, x, y):
    i = 3 * (y * 1920 + x)
    return (19595 * rgb[i] + 38470 * rgb[i + 1] + 7471 * rgb[i + 2] + 32768) >> 16


def balcony(rgb):
    # The first shot holds still for 60 frames. Include the thin railings.
    return bytes(luma(rgb, x, y) for y in range(180, 390) for x in range(710, 982))


def difference(a, b):
    return sum(abs(x - y) for x, y in zip(a, b)) / len(a)


def sphere(frame):
    # Same centre, radius and fixed timestep as GfxBenchmark::drawMotionTest.
    a = frame * math.pi / 90
    x, y, z = 1.25 * math.sin(a), .15 * math.sin(2 * a), 2.4 + .3 * math.cos(a)
    return x, y, z, x*x + y*y + z*z - .26**2


def uncovered(frame):
    focal = 540 * math.sqrt(3)  # 60 degree vertical field of view

    def distance(x, y, ball):
        # Ray/sphere discriminant divided by the length of its screen gradient.
        # Positive inside, approximately pixel distance close to the silhouette.
        u, v, z, c = ball
        t = x*u + y*v + focal*z
        return (t*t - c*(x*x + y*y + focal*focal)) / max(2 * math.hypot(u*t - c*x, v*t - c*y), 1e-8)

    current, previous = sphere(frame), sphere(frame - 1)
    cx = int(960 + focal * previous[0] / previous[2])
    cy = int(540 - focal * previous[1] / previous[2])
    for y in range(cy - 160, cy + 160):
        for x in range(cx - 160, cx + 160):
            q, r = x - 959.5, 539.5 - y
            # Exclude pixels with genuine partial coverage by this frame's sphere.
            if 1.6 <= -distance(q, r, current) <= 12 and distance(q, r, previous) >= 0:
                yield x, y


def measure(exe, base, mode):
    env = environment("performance", lighting="pbr", sky="physical", aa="taa", tsr="67", stability=mode,
                      wind="off", exposure="manual", motion_blur="off", dof="off")
    clean, moving = base / (mode + "-background"), base / (mode + "-sphere")
    frames = (40, 44, 48, 50, 85, 90, 92, 99)
    capture_frames(exe, clean, env, (*range(40, 57), *frames[4:]), 108)
    env["EUGENIX_BISTRO_MOTION_TEST"] = "on"
    capture_frames(exe, moving, env, frames, 108)

    def read(folder, frame):
        w, h, rgb = pixels(folder, frame)
        if (w, h) != (1920, 1080) or len(rgb) != 3 * w * h:
            raise RuntimeError(f"Incomplete frame {frame}")
        return rgb

    still = [balcony(read(clean, i)) for i in range(40, 57)]
    flicker = sum(difference(a, b) for a, b in zip(still, still[1:])) / 16
    # Compare horizontal neighbours only, without wrapping at the ends of rows.
    width = 982 - 710
    rows = [a[i:i + width] for a in still for i in range(0, len(a), width)]
    contrast = sum(difference(row[:-1], row[1:]) for row in rows) / len(rows)
    errors = []
    for frame in frames:
        reference, sample = read(clean, frame), read(moving, frame)
        if reference == sample:
            raise RuntimeError("Missing test sphere")
        errors.extend(abs(luma(reference, x, y) - luma(sample, x, y)) for x, y in uncovered(frame))
    trail = sum(errors) / len(errors)
    print(mode, "flicker", flicker, "contrast", contrast, "uncovered error", trail, "pixels", len(errors))
    return flicker, contrast, trail


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="BistroStability") as tmp:
        before, after = (measure(sys.argv[1], Path(tmp), mode) for mode in ("off", "on"))
    if after[0] >= .85 * before[0] or after[1] < .90 * before[1]:
        raise RuntimeError("Insufficient shimmer reduction or excessive loss of contrast")
    if after[2] >= .95 * before[2]:
        raise RuntimeError("Newly exposed pixels did not converge towards the clean background")
