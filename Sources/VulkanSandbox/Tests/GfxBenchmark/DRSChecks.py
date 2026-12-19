"""Exercise GPU-driven scale changes without restarting the Bistro tour."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroWindowTest import run_window
from PerformanceTuning import environment, extract, resolution_stats


def toggle(data, wait, press):
    if "Bistro GPU passes: N/A" in data:
        return
    # Restart with cached targets, disable DRS, then restore it from native TAA.
    for count, key in enumerate((2, "End", "End"), 2):
        press(key)
        wait(" | 600 frames ", count)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="BistroDRS") as tmp:
        env = environment("performance", aa="taa", drs=360, wind="on", weather="rain", droplets="on")
        # No camera cuts. Even a scale change during warmup must preserve the display history.
        folder = Path(tmp)
        (folder / "bistro.camera").write_text("BistroCamera 1\n-12 3 -9 -150 18\n", encoding="ascii")
        env.update(EUGENIX_BISTRO_CAMERA="saved", EUGENIX_BISTRO_CAMERA_DIR=str(folder))
        log = run_window(sys.argv[1], folder, env, toggle)

    if "Bistro GPU passes: N/A" in log:
        print("GPU timestamps unavailable")
        sys.exit(77)
    tours = log.split("Bistro camera run | fixed")[1:]
    if len(tours) != 4:
        raise RuntimeError("Unexpected tour restart when adapting resolution")
    for tour, target in zip(tours, (360, 360, None, 360)):
        stats = resolution_stats(tour, "off", target)
        if ("TSR resolve" in tour) != bool(target) or ("TAA resolve" in tour) == bool(target):
            raise RuntimeError("Unexpected reconstruction pass")
        if not all(name in tour for name in ("Lens droplets", "Motion blur", "Depth of field", "600 queries")):
            raise RuntimeError("Incomplete GPU profile")
        # 60 warmup + 600 measured + one draining frame with two slots in flight.
        history = int(extract(r"Bistro AA taa \| frames since cut (\d+)", tour)[1])
        if history != 661:
            raise RuntimeError(f"Display history lost during a scale change ({history} frames)")
        if target:
            print(stats)
            if stats["drs_over_budget"] >= 570 and stats["frames_100"] == 600:
                raise RuntimeError("Sustained overload did not reduce resolution")
