"""Compare the packed pair baseline with unrestricted scratch groups on a recorded tour."""
from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BarrierChecks import run
from ImageHeapChecks import measure
from PassCullingChecks import settings
from Visual import difference
from Workloads import screenshot_options


def compare(exe, root, name, case, expected, *, frame=83, **options):
    folder = root / name
    folder.mkdir()
    env = settings(root, case, dict(options, dof="tour", motion_blur="cinema"))
    env["EUGENIX_BISTRO_ALIASING"] = "on"
    env["EUGENIX_BISTRO_IMAGE_STRATEGY"] = "first"  # Stage 37 baseline.
    before, catalog, pairs = measure(exe, env, "packed")
    after, current, groups = measure(exe, env, "auto")
    delta = catalog - current
    if any(len(pair) > 2 for pair in pairs):
        raise RuntimeError("Pair baseline already uses multi-image ranges")
    if expected:
        if not any(set(expected) <= set(group) for group in groups) or delta <= 0:
            raise RuntimeError(f"Missing multi-image savings {name} {groups} {delta}")
        if delta != (after["saved"] - after["padding"]) - (before["saved"] - before["padding"]):
            raise RuntimeError(f"Savings disagree with whole catalog {delta}")
        pin, _, selected = measure(exe, env, "auto", "--inspect", expected[1])
        if not pin["pinned"] or any(expected[1] in group for group in selected):
            raise RuntimeError(f"Pinned image was reused {selected}")
    elif delta or pairs != groups:
        raise RuntimeError("Native temporal SSR must keep its rotating bindings")

    for mode in ("packed", "auto"):
        env["EUGENIX_BISTRO_IMAGE_POOL"] = mode
        shot = screenshot_options(folder / (mode + ".png"), frame, visual=True, ui=False)
        run(exe, env, "--frames", str(frame + 3), *shot)
    diff = difference(exe, folder / "packed.png", folder / "auto.png", folder / "diff.png", 0, 10)
    print(name, "saved", delta, "groups", groups, "frame", frame, diff, flush=True)
    if diff["changed"]:
        raise RuntimeError("Multi-resource aliasing changed pixels")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro multi aliasing ") as directory:
        exe, root = Path(sys.argv[1]).resolve(), Path(directory)
        native = ("Display scratch", "Atmosphere", "GTAO raw")
        display = ("Display scratch", "DOF near", "Motion tiles")
        compare(exe, root, "native", "direct:deferred", native, ssr="off", ssgi="spatial")
        compare(exe, root, "tsr", "direct:compute", display, tsr="67", ssgi="temporal",
                weather="rain", droplets="on", frame=210)
        # FXAA writes scratch during focus, while Atmosphere still holds the far field.
        fxaa = ("Display scratch", "GTAO raw", "Bloom 0")
        compare(exe, root, "fxaa", "direct:forward", fxaa, ssr="off", aa="fxaa")
        compare(exe, root, "rotating", "direct:deferred", None, ssgi="temporal")
