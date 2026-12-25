"""Compare precompiled Bloom subgraphs with manual recording on the same Bistro tour."""
from pathlib import Path
import re
import sys
import tempfile

sys.dont_write_bytecode = True
from BarrierChecks import run
from PerformanceTuning import environment
from Visual import difference
from Workloads import screenshot_options


def trace(log):
    graph = re.search(r"Render graph: frame=0 passes=\d+ nodes=\d+ edges=\d+ omitted=0", log)
    steady = log.split("GPU lifetime: frame=8 ")[-1]
    spans = re.findall(r"Lifetime (Bloom \d+|Lens) nodes=(\d+)\.\.(\d+)", steady)
    sync = next((line for line in log.splitlines() if line.startswith("GPU sync steady:")), "")
    if not graph or "GPU lifetime: frame=8 " not in log or not spans or "omitted=0 limited=0" not in sync:
        raise RuntimeError(log[-2800:])
    return graph[0], spans, sync


def check(exe, folder):
    for mode, count, culled in (("classic", 4, 0), ("advanced", 10, 1), ("lens", 11, 0)):
        env = environment("performance", lighting="pbr", bloom=mode, exposure="auto", shadows="pcss")
        env.update(EUGENIX_BISTRO_SHADING="deferred", EUGENIX_BISTRO_BARRIERS="batched",
                   EUGENIX_VK_PIPELINE_CACHE_DIR=str(folder))
        shots = folder / mode
        shots.mkdir()
        traces = {}
        for path in ("manual", "compiled"):
            env["EUGENIX_BISTRO_GRAPH"] = "images" if path == "compiled" else path
            log = run(exe, env, "--frames", "12", "--graph", "--sync", "--lifetimes")
            expected = f"Bistro Bloom graph {path} | {mode}"
            if expected not in log:
                raise RuntimeError(log[-3000:])
            if path == "compiled":
                plan = re.search(rf"passes={count} edges=(\d+) culled={culled} transitions={count * 2}\b", log)
                if not plan or int(plan[1]) < count - 1:
                    raise RuntimeError(f"Incorrect plan for {mode}")
                print(expected, plan[0], flush=True)
            traces[path] = trace(log)
            options = screenshot_options(shots / (path + ".png"), 83, visual=True, ui=False)
            if expected not in run(exe, env, "--frames", "86", *options):
                raise RuntimeError(f"Visual run did not use {expected}")
        if traces["manual"] != traces["compiled"]:
            raise RuntimeError(f"Recorded graph, intervals or barriers changed: {traces}")
        diff = difference(exe, shots / "manual.png", shots / "compiled.png", shots / "diff.png", 0, 10)
        print("Bloom graph frame 83", mode, diff, flush=True)
        if diff["changed"]:
            raise RuntimeError(f"Graph compilation changed pixels in {mode}")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro graph ") as directory:
        check(Path(sys.argv[1]).resolve(), Path(directory))
