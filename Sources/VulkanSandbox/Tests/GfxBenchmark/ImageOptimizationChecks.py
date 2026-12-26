"""Compare the lifetime optimizer with stage 37 on identical camera samples and actual bindings."""
from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BarrierChecks import run
from ImageHeapChecks import measure, measure_log
from PassCullingChecks import settings
from UnifiedGraphChecks import records
from Visual import difference
from Workloads import screenshot_options


DISPLAY = {"Display scratch", "DOF near", "DOF far", "DOF packed", "Motion tiles", "Motion neighbors"}


def mixed_resolution(groups):
    return any(DISPLAY.intersection(group) and set(group) - DISPLAY for group in groups)


def dynamic_resolution(exe, root):
    env = settings(root, "direct:deferred", dict(drs=60, dof="tour", motion_blur="cinema"))
    env.update(EUGENIX_BISTRO_ALIASING="on", EUGENIX_BISTRO_IMAGE_POOL="auto")
    log = run(exe, env, "--frames", "12", "--lifetimes", "--sync")
    stats, = records(log, "Bistro image optimizer ")
    _, _, groups = measure_log(log, "auto")
    if not stats["drs"] or mixed_resolution(groups) or not any(DISPLAY.intersection(g) for g in groups):
        raise RuntimeError(f"Display and render domains must remain separate during DRS {groups}")


def compare(exe, root, name, case, *, pin=None, **options):
    folder = root / name
    folder.mkdir()
    env = settings(root, case, dict(options, dof="tour", motion_blur="cinema"))
    env.update(EUGENIX_BISTRO_ALIASING="on", EUGENIX_BISTRO_IMAGE_STRATEGY="first")
    extra = ("--inspect", pin) if pin else ()
    before, catalog, _ = measure(exe, env, "auto", *extra)
    del env["EUGENIX_BISTRO_IMAGE_STRATEGY"]
    log = run(exe, env, "--frames", "12", "--lifetimes", "--sync", *extra)
    after, actual, groups = measure_log(log, "auto")
    stats, = records(log, "Bistro image optimizer ")
    delta = catalog - actual
    print(name, stats, "saved", delta, groups, flush=True)
    if (stats["first"] != before["bytes"] or stats["selected"] != after["bytes"] or
            not 0 < stats["visited"] <= 4096 or after["images"] != before["images"] or
            delta != before["bytes"] - after["bytes"] or delta < 0):
        raise RuntimeError("Predicted cold heap cost differs from actual allocations")
    if pin and (not after["pinned"] or any(pin in group for group in groups)):
        raise RuntimeError("Inspector image was reused")
    if "tsr" in options and (not delta or not mixed_resolution(groups)):
        raise RuntimeError("No reuse across fixed render and display resolutions")

    # The runner disallows --inspect with --visual-test or a hidden UI.
    if pin:
        return
    for strategy in ("first", "auto"):
        env["EUGENIX_BISTRO_IMAGE_STRATEGY"] = strategy
        shot = screenshot_options(folder / (strategy + ".png"), 83, visual=True, ui=False)
        run(exe, env, "--frames", "86", *shot)
    diff = difference(exe, folder / "first.png", folder / "auto.png", folder / "diff.png", 0, 10)
    print(name, "frame 83", diff, flush=True)
    if diff["changed"]:
        raise RuntimeError("Lifetime optimization changed pixels")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro optimizer ") as directory:
        exe, root = Path(sys.argv[1]).resolve(), Path(directory)
        compare(exe, root, "compute", "direct:compute", tsr="67", ssgi="temporal")
        compare(exe, root, "deferred", "direct:deferred", tsr="75", ssr="off", ssgi="spatial")
        compare(exe, root, "inspect", "direct:deferred", tsr="75", pin="GTAO raw")
        compare(exe, root, "native", "direct:forward", aa="fxaa", ssr="off")
        dynamic_resolution(exe, root)
