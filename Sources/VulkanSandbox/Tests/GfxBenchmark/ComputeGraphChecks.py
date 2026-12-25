"""Verify mixed graphics/compute plans against manual recording on the Bistro tour."""
from pathlib import Path
import re
import sys
import tempfile

sys.dont_write_bytecode = True
from BarrierChecks import run
from PerformanceTuning import environment
from Visual import difference
from Workloads import screenshot_options


def compare(exe, folder, shading, shadows, profile, passes, compute, barriers):
    env = environment("performance", lighting="pbr", shadows=shadows, contacts="on")
    env.update(EUGENIX_BISTRO_SHADING=shading, EUGENIX_BISTRO_SHADOW_PROFILER=profile,
               EUGENIX_BISTRO_BARRIERS="batched", EUGENIX_VK_PIPELINE_CACHE_DIR=str(folder))
    shots = folder / shadows
    shots.mkdir()
    stats = {}
    for path in ("manual", "compiled"):
        env["EUGENIX_BISTRO_GRAPH"] = "images" if path == "compiled" else path
        log = run(exe, env, "--frames", "12", "--sync", "--graph")
        if path == "manual" and ("Bistro ray queries unavailable" in log or
                                 "Bistro compute lighting unavailable" in log):
            print("Unsupported lighting configuration", shading, shadows, flush=True)
            return False
        expected = f"Bistro Lighting graph {path} | {shading}"
        if path == "compiled":
            expected += f" | passes={passes} compute={compute} edges={passes - 1} barriers={barriers}"
        sync = next((line for line in log.splitlines() if line.startswith("GPU sync steady:")), "")
        if expected not in log or "omitted=0 limited=0" not in sync or "Render graph: frame=0" not in log:
            raise RuntimeError(f"Expected {expected}\n{sync}\n{log[-2600:]}")
        stats[path] = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", sync)}
        print(shadows, expected, sync, flush=True)
        options = screenshot_options(shots / (path + ".png"), 83, visual=True, ui=False)
        if expected not in run(exe, env, "--frames", "86", *options):
            raise RuntimeError(f"Visual run did not use {expected}")

    # Trace and fill only write the mask. Fill needs one extra same-layout image barrier.
    manual, compiled = stats["manual"], stats["compiled"]
    if manual["global"] - compiled["global"] != int(shadows != "pcss") + int(shadows == "checkerboard"):
        raise RuntimeError(f"Unexpected global dependencies: {stats}")
    if compiled["images"] - manual["images"] != int(shadows == "checkerboard"):
        raise RuntimeError(f"Unexpected image dependencies: {stats}")
    diff = difference(exe, shots / "manual.png", shots / "compiled.png", shots / "diff.png", 0, 10)
    print("Bistro lighting frame 83", shading, shadows, diff, flush=True)
    if diff["changed"]:
        raise RuntimeError(f"Lighting graph changed pixels in {shadows}")
    return True


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro compute ") as directory:
        exe = Path(sys.argv[1]).resolve()
        folder = Path(directory)
        cases = (("compute", "pcss", "on", 2, 1, 8),
                 ("deferred", "soft", "off", 4, 3, 12),
                 ("compute16", "checkerboard", "on", 5, 5, 13))
        if not any([compare(exe, folder, *case) for case in cases]):
            sys.exit(77)
