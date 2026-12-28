"""Isolate the moving shadows of the Pulse range from the motion of the targets."""
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).parent / "Benchmark"))
from Visual import difference


def capture(exe, folder, frame, shadows):
    image = folder / f"{frame}-{shadows}.png"
    process = subprocess.run([exe, "85", "--visual-test", "--no-ui", "--local-shadows", shadows,
                              "--frames", str(frame + 2), "--shot-frame", str(frame), "--screenshot", image],
                             cwd=folder, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
    log = process.stdout.decode(errors="replace")
    if process.returncode or not image.is_file() or any(
            error in log for error in ("VUID-", "SYNC-HAZARD", "ERROR VALIDATION")):
        raise RuntimeError(log[-3000:])
    return image


def check(exe, folder):
    masks = []
    for frame in (2, 54):
        # Subtract at the same simulation time so the discs themselves cancel out.
        on = capture(exe, folder, frame, "on")
        off = capture(exe, folder, frame, "off")
        mask = folder / f"shadows-{frame}.png"
        result = difference(exe, on, off, mask, 2, 15)
        print(f"Frame {frame}: {result['changed']} shadowed pixels")
        if result["changed"] < 1000:
            raise RuntimeError("Missing local shadows")
        masks.append(mask)
    motion = difference(exe, *masks, folder / "motion.png", 8, 15)
    print(f"Shadow mask changed at {motion['changed']} pixels")
    if motion["changed"] < 300:
        raise RuntimeError("The shadow atlas appears frozen")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        check(Path(sys.argv[1]).resolve(), Path(directory))
