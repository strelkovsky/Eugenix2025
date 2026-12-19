"""Exercise TSR reconstruction, display-space velocity and runtime target recreation."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from BistroWindowTest import run_window
from MotionChecks import check
from PerformanceTuning import environment


def compare(exe, folder):
    frames = (44, 112, 210, 211)
    for mode in ("off", "67"):
        env = environment("performance", aa="taa", tsr=mode, dof="off", motion_blur="off")
        capture_frames(exe, folder / mode, env, frames, 220)
    for frame in frames:
        native = pixels(folder / "off", frame)
        scaled = pixels(folder / "67", frame)
        if native[:2] != (1920, 1080) or scaled[:2] != native[:2]:
            raise RuntimeError(f"Unexpected display resolution at {frame}")
        # Compare distributed samples in all three channels. Allow small changes
        # in silhouettes, screen-space effects and LOD, but reject a shifted image.
        left, right = native[2][::37], scaled[2][::37]
        error = sum(abs(a - b) for a, b in zip(left, right)) / len(left)
        print("Frame", frame, "mean absolute error", error)
        if len(left) != len(right) or not 0 < error < 12:
            raise RuntimeError(f"Unexpected TSR reconstruction error at {frame}")


def toggle(data, wait, press):
    for count, key in enumerate(("Home", "Y", "Y"), 2):
        press(key)
        wait(" | 600 frames ", count)


if __name__ == "__main__":
    exe = sys.argv[1]
    with tempfile.TemporaryDirectory(prefix="BistroTSR") as tmp:
        folder = Path(tmp)
        compare(exe, folder)
        env = environment("performance", aa="taa", tsr="67")
        env.update(EUGENIX_BISTRO_MOTION_VIEW="on", EUGENIX_BISTRO_MOTION_TEST="on")
        capture_frames(exe, folder, env, (0, 1, 44, 59, 61, 210, 211), 225)
        check(folder)
        env = environment("performance", aa="taa", tsr="85", dof="tour", motion_blur="cinema",
                          wind="on", weather="rain", droplets="on")
        log = run_window(exe, folder, env, toggle)

    tours = log.split("Bistro camera run | tour")[1:]
    modes = (("85", "1632x918"), ("75", "1440x810"), ("100", "1920x1080"), ("75", "1440x810"))
    if len(tours) != len(modes):
        raise RuntimeError("Missing resolution switches")
    for tour, (scale, size) in zip(tours, modes):
        if f"Bistro TSR {scale}% | render {size} | output 1920x1080" not in tour:
            raise RuntimeError(f"Unexpected resolution for {scale}%")
        if ("TSR resolve" in tour) != (scale != "100") or "TAA resolve" in tour:
            raise RuntimeError(f"Unexpected temporal pass at {scale}%")
        if not all(name in tour for name in ("Depth of field", "Motion blur", "Lens droplets")):
            raise RuntimeError("Missing display-space effects")
