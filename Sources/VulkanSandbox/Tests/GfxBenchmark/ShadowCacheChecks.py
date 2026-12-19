"""Compare cached wind shadows against full redraws and check cache lifetime."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from PerformanceTuning import environment, extract, run_window


def settings(mode):
    return environment("performance", lighting="pbr", sky="physical", wind="on", csm="on",
                       shadow_cache=mode, aa="fxaa", ssr="off", contacts="off", ao="ssao",
                       ssgi="off", exposure="manual", motion_blur="off", dof="off", grade="off",
                       volumetrics="off", shadows="pcss", local_shadows="off", bloom="classic")


def compare(exe, folder, fixed):
    # A stationary cypress tests removal of previous leaf depths. The tour
    # crosses snapped tile boundaries and a camera cut at frame 210.
    frames = (44, 76, 120) if fixed else (119, 209, 210, 211, 307)
    for mode in ("off", "on"):
        env = settings(mode)
        if fixed:
            env.update(EUGENIX_BISTRO_CAMERA="saved", EUGENIX_BISTRO_CAMERA_DIR=str(folder))
        capture_frames(exe, folder / mode, env, frames, frames[-1] + 8)

    for frame in frames:
        full, cached = (pixels(folder / mode, frame) for mode in ("off", "on"))
        if full[:2] != (1920, 1080) or full[:2] != cached[:2] or len(full[2]) != 1920 * 1080 * 3 or len(cached[2]) != len(full[2]):
            raise RuntimeError(f"Incomplete capture at {frame}")
        # Allow isolated rasterization differences on other drivers.
        changes = sum(abs(a - b) > 3 for a, b in zip(full[2][1::15], cached[2][1::15]))
        print("Fixed" if fixed else "Tour", frame, "changed samples", changes)
        if changes > 30:
            raise RuntimeError(f"Cached shadow mismatch at frame {frame}")


def toggle(data, wait, press):
    press("Delete")
    wait(" | 600 frames ", 2)
    press("Insert")
    wait(" | 600 frames ", 3)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="BistroShadowCache") as tmp:
        folder = Path(tmp)
        (folder / "bistro.camera").write_text("BistroCamera 1\n-12 3 -9 -150 18\n", encoding="ascii")
        exe = sys.argv[1]
        compare(exe, folder, True)
        compare(exe, folder, False)
        log = run_window(exe, folder, settings("off"), toggle)

    full, cached, calm = log.split("Bistro camera run | tour")[1:]
    pattern = r"Bistro shadow cache (on|off) \| static updates (\d+) (\d+) \| resident ([\d.]+) MiB"
    before, during, after = (extract(pattern, tour) for tour in (full, cached, calm))
    if before.groups() != ("off", "0", "0", "0.00") or after.groups() != ("off", "0", "0", during[4]):
        raise RuntimeError("Unexpected shadow cache allocation or reuse")
    if during[1] != "on" or float(during[4]) < 32 or "updates 600 600" not in cached:
        raise RuntimeError("Missing dynamic cascades or static depth")
    still = extract(r"Bistro CSM on .* updates (\d+) (\d+)", calm)
    if during.group(2, 3) != still.groups() or not all(0 < int(n) < 600 for n in still.groups()):
        raise RuntimeError("Static refreshes should follow the same snapped tiles as calm weather")
