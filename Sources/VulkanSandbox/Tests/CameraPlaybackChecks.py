"""Verify camera paths through the real test runner, including a different playback FPS."""
from pathlib import Path
import subprocess
import sys
import tempfile


def run(key, *args, expected=0):
    result = subprocess.run([sys.argv[1], key, "--no-ui", *args], timeout=35)
    if result.returncode != expected:
        raise RuntimeError(f"{key} {args} returned {result.returncode}, expected {expected}")


with tempfile.TemporaryDirectory() as folder:
    root = Path(folder)
    path = root / "camera test.cam"
    before = root / "before.png"
    after = root / "after.png"
    run("36", "--camera-record", path, "--frames", "5", "--fps", "30",
        "--screenshot", before, "--shot-frame", "4")
    rows = path.read_text().splitlines()
    if rows[0] != "EugenixCamera 1 36 5" or len(rows) != 6 or float(rows[-1].split()[0]) != 4 / 30:
        raise RuntimeError("Incorrect camera sample times")

    run("36", "--camera-play", path, "--fps", "60", "--screenshot", after, "--shot-frame", "8")
    if before.read_bytes() != after.read_bytes():
        raise RuntimeError("Recorded and replayed views differ")
    run("36", "--camera-play", path)
    run("35", "--camera-play", path, expected=1)
    run("36", "--camera-play", path, "--camera-record", path, "--frames", "2", expected=2)
    run("36", "--camera-record", path, "--frames", "1", expected=1)
    if rows != path.read_text().splitlines():
        raise RuntimeError("Camera file overwritten")

    # A different second key must affect rendering. Verify warmup, cut and loop at exact frame indices.
    pose = rows[1].split()
    pose[0], pose[1], pose[-1] = "0.5", str(float(pose[1]) + 3), "1"
    path.write_text("EugenixCamera 1 36 2\n" + rows[1] + "\n" + " ".join(pose) + "\n")
    for frame, same in [(2, True), (3, False), (5, True)]:
        image = root / f"{frame}.png"
        run("36", "--camera-play", path, "--fps", "4", "--camera-loop", "--camera-warmup", "1",
            "--screenshot", image, "--shot-frame", str(frame))
        if (image.read_bytes() == before.read_bytes()) != same:
            raise RuntimeError(f"Unexpected camera pose at frame {frame}")
    path.write_text("EugenixCamera 1 36 2\n" + rows[1] + "\n")
    run("36", "--camera-play", path, expected=1)
    path.unlink()
    run("3", "--camera-record", path, "--frames", "1", expected=1)
    if path.exists():
        raise RuntimeError("A camera-less sample created a track")
