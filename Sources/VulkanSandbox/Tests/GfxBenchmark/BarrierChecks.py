"""Compare Bistro's conservative, scoped and batched barriers on the same recorded tour."""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Benchmark"))
from Visual import difference
from Workloads import screenshot_options
from PerformanceTuning import environment


def run(exe, env, *options):
    result = subprocess.run([exe, "81", "--frames-in-flight", "2", *options], env=env,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90)
    log = result.stdout.decode(errors="replace")
    issue = re.search(r"\[Error\]|VUID-|SYNC-HAZARD|ERROR VALIDATION", log)
    if issue:
        raise RuntimeError(log[issue.start():issue.start() + 2400])
    if result.returncode or f"Bistro barriers {env['EUGENIX_BISTRO_BARRIERS']}" not in log:
        raise RuntimeError(log[-2400:])
    return log


def check(exe, folder):
    stats = {}
    for mode in ("broad", "scoped", "batched"):
        env = environment("performance", lighting="pbr", ssr="on", shadows="pcss")
        env.update(EUGENIX_BISTRO_SHADING="deferred", EUGENIX_BISTRO_BARRIERS=mode,
                   EUGENIX_VK_PIPELINE_CACHE_DIR=str(folder))
        log = run(exe, env, "--frames", "12", "--sync")
        line = next((row for row in log.splitlines() if row.startswith("GPU sync steady:")), "")
        counts = {key: int(value) for key, value in re.findall(r"(\w+)=(\d+)", line)}
        print(mode, line, flush=True)
        if not counts or counts["omitted"] or counts["limited"] or not counts["pairs"]:
            raise RuntimeError(log[-2600:])
        stats[mode] = counts
        options = screenshot_options(folder / (mode + ".png"), 83, visual=True, ui=False)
        run(exe, env, "--frames", "86", *options)

    broad, scoped = stats["broad"], stats["scoped"]
    if any(scoped[key] != broad[key] for key in ("images", "pairs", "unknown")):
        raise RuntimeError(f"Different resource usage: {stats}")
    if scoped["wide"] >= broad["wide"] or scoped["global"] >= broad["global"]:
        raise RuntimeError(f"No reduction in broad or global barriers: {stats}")
    batched = stats["batched"]
    for key in ("images", "global", "wide", "repeated", "pairs", "review", "unknown", "linked"):
        if scoped[key] != batched[key]:
            raise RuntimeError(f"Batching changed {key}: {stats}")
    # An alias handoff always submits memory and layout barriers together.
    if scoped["batches"] != scoped["saved"] or scoped["largest"] > 2:
        raise RuntimeError(f"Unexpected grouping outside alias handoffs: {stats}")
    if batched["batches"] <= scoped["batches"] or batched["largest"] < 4:
        raise RuntimeError(f"Expected a batched G-Buffer and depth: {stats}")
    delta = batched["saved"] - scoped["saved"]
    if delta <= 0 or scoped["calls2"] != batched["calls2"] + delta:
        raise RuntimeError(f"Unexpected pipeline barrier count: {stats}")

    for before, after in (("broad", "scoped"), ("scoped", "batched")):
        diff = difference(exe, folder / (before + ".png"), folder / (after + ".png"),
                          folder / (after + "-diff.png"), 0, 10)
        print("Bistro frame 83", before, after, diff, flush=True)
        if diff["changed"]:
            raise RuntimeError("Barrier modes produced different pixels")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro barriers ") as directory:
        check(Path(sys.argv[1]).resolve(), Path(directory))
