"""Verify mip, face and mesh buffer barriers against the whole-resource graph."""
from pathlib import Path
import re
import sys
import tempfile

sys.dont_write_bytecode = True
from BarrierChecks import run
from PerformanceTuning import environment
from Visual import difference
from Workloads import screenshot_options


def counters(log, prefix):
    line = next((row for row in log.splitlines() if row.startswith(prefix)), "")
    if "omitted=0 limited=0" not in line:
        raise RuntimeError(f"Incomplete capture: {line}\n{log[-1800:]}")
    return {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", line)}


def compare(exe, folder, submission):
    env = environment(submission + ":deferred", lighting="pbr", ssr="on", shadows="pcss")
    env.update(EUGENIX_BISTRO_PYRAMID="mips", EUGENIX_BISTRO_OCCLUSION="on",
               EUGENIX_BISTRO_BARRIERS="batched", EUGENIX_BISTRO_TRIANGLES="stats",
               EUGENIX_BISTRO_MESHLET_HISTORY="packed", EUGENIX_BISTRO_OCCLUSION_SCOPE="hierarchical",
               EUGENIX_VK_PIPELINE_CACHE_DIR=str(folder))
    shots = folder / submission
    shots.mkdir()
    stats = {}
    for mode in ("whole", "compiled"):
        env["EUGENIX_BISTRO_GRAPH"] = mode
        log = run(exe, env, "--frames", "12", "--sync", "--graph")
        if f"Bistro {submission} unavailable" in log or "Bistro GPU indirect unavailable" in log:
            print("Unsupported submission", submission, flush=True)
            return False
        expected = "Bistro subresources " + ("on | probe faces=6" if mode == "compiled" else "off")
        if expected not in log or "Render graph: frame=0" not in log:
            raise RuntimeError(log[-2500:])
        startup = counters(log, "GPU sync:")
        frame = stats[mode] = counters(log, "GPU sync steady:")
        print(submission, mode, "nonzero layers", startup["nonzeroLayers"], frame, flush=True)
        if mode == "compiled":
            plan = re.search(r"Bistro pyramid graph \| levels=(\d+) edges=(\d+)", log)
            if not plan or int(plan[1]) != int(plan[2]) + 1 or frame["singleMip"] < int(plan[2]):
                raise RuntimeError("Missing depth mip dependencies")
            if startup["nonzeroLayers"] < 5 or startup["nonzeroLayers"] % 5:
                raise RuntimeError("Incomplete cube face transitions")
            if submission == "taskshader" and not frame["partialBuffers"]:
                raise RuntimeError("Missing indirect stream byte ranges")
        options = screenshot_options(shots / (mode + ".png"), 83, visual=True, ui=False)
        if expected not in run(exe, env, "--frames", "86", *options):
            raise RuntimeError(f"Visual run did not use {mode}")

    before, after = stats["whole"], stats["compiled"]
    if after["review"] > before["review"] or after["global"] >= before["global"]:
        raise RuntimeError(f"Unexpected dependencies: {stats}")
    if before["global"] - after["global"] != after["singleMip"] - before["singleMip"]:
        raise RuntimeError(f"Expected one image barrier per replaced global barrier: {stats}")
    diff = difference(exe, shots / "whole.png", shots / "compiled.png", shots / "diff.png", 0, 10)
    print("Bistro subresources frame 83", submission, diff, flush=True)
    if diff["changed"]:
        raise RuntimeError(f"Subresource tracking changed pixels in {submission}")
    return True


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro ranges ") as directory:
        results = [compare(Path(sys.argv[1]).resolve(), Path(directory), mode)
                   for mode in ("temporal", "taskshader")]
        if not any(results):
            sys.exit(77)
