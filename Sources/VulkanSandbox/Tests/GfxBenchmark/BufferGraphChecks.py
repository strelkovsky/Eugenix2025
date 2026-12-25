"""Compare manual culling dependencies and compiled buffer barriers on the same camera tour."""
from pathlib import Path
import re
import sys
import tempfile

sys.dont_write_bytecode = True
from BarrierChecks import run
from PerformanceTuning import environment
from Visual import difference
from Workloads import screenshot_options


def compare(exe, folder, submission, passes):
    env = environment("performance", lighting="pbr", shadows="pcss")
    env.update(EUGENIX_BISTRO_SUBMISSION=submission, EUGENIX_BISTRO_SHADING="deferred",
               EUGENIX_BISTRO_BARRIERS="batched", EUGENIX_BISTRO_OCCLUSION="on",
               EUGENIX_BISTRO_MESHLET_HISTORY="packed", EUGENIX_BISTRO_OCCLUSION_SCOPE="hierarchical",
               EUGENIX_VK_PIPELINE_CACHE_DIR=str(folder))
    shots = folder / submission
    shots.mkdir()
    stats = {}
    for path in ("manual", "compiled"):
        # Keep image plans identical and vary only the buffer dependency source.
        env["EUGENIX_BISTRO_GRAPH"] = "images" if path == "manual" else "whole"
        log = run(exe, env, "--frames", "12", "--sync", "--graph")
        if f"Bistro {submission} unavailable" in log or "Bistro GPU indirect unavailable" in log:
            print("Unsupported submission", submission, flush=True)
            return False
        expected = f"Bistro Buffer graph {path}"
        sync = next((line for line in log.splitlines() if line.startswith("GPU sync steady:")), "")
        if expected not in log or "omitted=0 limited=0" not in sync or "Render graph: frame=0" not in log:
            raise RuntimeError(f"Expected {expected}\n{sync}\n{log[-2600:]}")
        counts = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", sync)}
        stats[path] = counts
        print(submission, path, sync, flush=True)
        if path == "compiled":
            plan = re.search(rf"{expected} \| passes={passes} edges=(\d+) barriers=(\d+)", log)
            if not plan or not counts["buffers"] or counts["buffers"] != int(plan[2]):
                raise RuntimeError(f"Recorded barriers differ from {submission} plan: {log[-2600:]}")
        options = screenshot_options(shots / (path + ".png"), 83, visual=True, ui=False)
        if expected not in run(exe, env, "--frames", "86", *options):
            raise RuntimeError(f"Visual run did not use {expected}")
    manual, compiled = stats["manual"], stats["compiled"]
    if manual["buffers"] or compiled["global"] >= manual["global"] or compiled["review"] > manual["review"]:
        raise RuntimeError(f"Unexpected buffer synchronization: {stats}")
    if any(manual[k] != compiled[k] for k in ("images", "pairs", "unknown")):
        raise RuntimeError(f"Changed resource accesses: {stats}")
    diff = difference(exe, shots / "manual.png", shots / "compiled.png", shots / "diff.png", 0, 10)
    print("Bistro buffer graph frame 83", submission, diff, flush=True)
    if diff["changed"]:
        raise RuntimeError(f"Buffer graph changed pixels in {submission}")
    return True


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro buffers ") as directory:
        exe = Path(sys.argv[1]).resolve()
        modes = (("bindless", 4), ("hiz", 6), ("temporal", 7), ("taskshader", 9))
        results = [compare(exe, Path(directory), mode, count) for mode, count in modes]
        if not any(results):
            sys.exit(77)
