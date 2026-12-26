"""Verify post-cull scratch lifetimes against actual Vulkan allocations and Bistro pixels."""
from pathlib import Path
import re
import sys
import tempfile

sys.dont_write_bytecode = True
from BarrierChecks import run
from PassCullingChecks import settings
from UnifiedGraphChecks import records
from Visual import difference
from Workloads import screenshot_options


def capture(exe, env, mode, *options):
    env["EUGENIX_BISTRO_IMAGE_POOL"] = mode
    log = run(exe, env, "--frames", "12", "--sync", "--lifetimes", *options)
    memory = records(log, "GPU lifetime: frame=8 ")[0]
    if memory["untracked"] or memory["omitted"]:
        raise RuntimeError(f"Incomplete resource catalog {memory}")
    if mode == "fixed":
        return memory["catalog"], {}, []
    pool = records(log, f"Bistro image pool {mode} |")[-1]
    pairs = [row.split(" | ")[1].split(" + ") for row in log.splitlines() if row.startswith("Bistro image alias | ")]
    names = [name for pair in pairs for name in pair]
    if pool["images"] - pool["blocks"] != len(pairs) or len(set(names)) != 2 * len(pairs):
        raise RuntimeError(f"Inconsistent bindings {pool} {pairs}")
    frame = log.split("GPU lifetime: frame=8 ")[1]
    shared = dict(re.findall(r"  Lifetime (.+?) nodes=.*?allocation=(\d+) shared=1", frame))
    for a, b in pairs:
        if shared.get(a, "0") == "0" or shared[a] != shared.get(b):
            raise RuntimeError(f"No common allocation for {a} and {b} in {shared}")
    print(mode, memory["catalog"], pool, pairs, flush=True)
    return memory["catalog"], pool, pairs


def check(exe, root, name, case, **options):
    folder = root / name
    folder.mkdir()
    env = settings(root, case, options)
    env.update(EUGENIX_BISTRO_ALIASING="on", EUGENIX_BISTRO_AO_VIEW="on" if name == "culled" else "off")
    fixed, _, _ = capture(exe, env, "fixed")
    separate, baseline, _ = capture(exe, env, "separate")
    auto, pool, pairs = capture(exe, env, "auto")
    if baseline["images"] != pool["images"] or baseline["saved"] or baseline["blocks"] != baseline["images"]:
        raise RuntimeError("Reference must use independent allocations for the same live images")
    net = pool["saved"] - pool["padding"]
    if separate - auto != net or baseline["resident"] - pool["resident"] != net:
        raise RuntimeError(f"Pool accounting disagrees with catalog {separate - auto} vs {pool}")
    if name == "culled":
        if pool["images"] != 2 or auto >= fixed:
            raise RuntimeError("Culled bloom images still allocated")
    elif not pairs or auto >= fixed:
        raise RuntimeError(f"Expected savings over fixed bindings {fixed} vs {auto}")

    for mode in ("fixed", "separate", "auto"):
        env["EUGENIX_BISTRO_IMAGE_POOL"] = mode
        shot = screenshot_options(folder / (mode + ".png"), 83, visual=True, ui=False)
        run(exe, env, "--frames", "86", *shot)
    for mode in ("fixed", "separate"):
        diff = difference(exe, folder / (mode + ".png"), folder / "auto.png", folder / (mode + "-diff.png"), 0, 10)
        delta = (fixed if mode == "fixed" else separate) - auto
        print(name, mode, "vs auto", delta, diff, flush=True)
        if diff["changed"]:
            raise RuntimeError("Aliasing changed Bistro pixels")

    if name == "native":
        if ["Atmosphere", "GTAO raw"] not in pairs or not any("DOF near" in pair for pair in pairs):
            raise RuntimeError("Expected reuse between GI, AO, atmosphere and camera passes")
        _, preview, pinned = capture(exe, env, "auto", "--inspect", "GTAO raw")
        if not preview["pinned"] or any("GTAO raw" in pair for pair in pinned):
            raise RuntimeError("Inspector preview may be overwritten")
        env["EUGENIX_BISTRO_AO"] = "gtao"
        _, _, spatial = capture(exe, env, "auto")
        if any(set(pair) == {"Atmosphere", "GTAO raw"} for pair in spatial):
            raise RuntimeError("Spatial AO needs simultaneous input and output")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro image aliasing ") as directory:
        exe, root = Path(sys.argv[1]).resolve(), Path(directory)
        check(exe, root, "native", "direct:deferred", ssr="off", ssgi="spatial", dof="tour", motion_blur="cinema")
        check(exe, root, "upscale", "direct:compute", tsr="67", ssgi="temporal", dof="tour", motion_blur="cinema")
        check(exe, root, "culled", "hiz:deferred")
