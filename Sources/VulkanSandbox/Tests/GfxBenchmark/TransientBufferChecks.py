"""Verify real buffer bindings, alias handoffs and rendered output for two frames in flight."""
from pathlib import Path
import re
import sys
import tempfile

sys.dont_write_bytecode = True
from BarrierChecks import run
from PerformanceTuning import environment
from Visual import difference
from Workloads import screenshot_options


def fields(row):
    return {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", row)}


def capture(exe, env, mode, *, inspect=False):
    env["EUGENIX_BISTRO_BUFFER_POOL"] = mode
    extra = ["--inspect", "Occluder commands"] if inspect else []
    log = run(exe, env, "--frames", "12", "--lifetimes", "--sync", *extra)
    submission = env["EUGENIX_BISTRO_SUBMISSION"]
    if f"Bistro {submission} unavailable" in log or "Bistro GPU indirect unavailable" in log:
        return None
    sync = fields(next(row for row in log.splitlines() if row.startswith("GPU sync steady:")))
    frame = log.split("GPU lifetime: frame=8 ")[-1]
    memory = fields(frame.splitlines()[0])
    if memory["omitted"] or memory["untracked"] or sync["omitted"] or sync["limited"] or sync["review"]:
        raise RuntimeError(log[-3000:])
    pools = [fields(row) for row in log.splitlines() if row.startswith("Bistro buffer pool |")]
    print(submission, mode, "catalog", memory["catalog"], "pool", pools, flush=True)
    if mode == "off":
        if pools:
            raise RuntimeError("Unexpected pool in the baseline")
        legacy = fields(next(row for row in log.splitlines() if row.startswith("Bistro command buffers |")))
        return memory["catalog"], legacy["bytesPerSlot"], 0

    hiz = submission == "hiz"
    reuse = hiz and mode == "on" and not inspect
    if len(pools) != 2 or {p["frameSlot"] for p in pools} != {0, 1}:
        raise RuntimeError("Expected one cached pool per frame slot")
    for p in pools:
        if p["buffers"] != 2 + hiz or p["blocks"] != 1 or p["pinned"] != inspect:
            raise RuntimeError(f"Unexpected buffer bindings {p}")
        if p["separate"] - p["bytes"] != p["saved"] or bool(p["saved"]) != reuse or p["handoffs"] != int(reuse):
            raise RuntimeError(f"Unexpected physical layout {p}")

    spans = re.findall(r"Lifetime (Indirect|Gathered|Occluder) commands nodes=(\d+)\.\.(\d+) .*allocation=(\d+) shared=1", frame)
    if len(spans) != pools[0]["buffers"] or len({row[3] for row in spans}) != 1:
        raise RuntimeError(f"Missing shared allocation IDs {spans}")
    if inspect and "GPU inspector: Occluder commands" not in log:
        raise RuntimeError("Missing depth command snapshot")
    return memory["catalog"], pools[0]["bytes"], pools[0]["saved"]


def check(exe, folder, submission):
    env = environment(submission + ":deferred", lighting="pbr", shadows="pcss")
    env.update(EUGENIX_BISTRO_GRAPH="compiled", EUGENIX_BISTRO_BARRIERS="batched",
               EUGENIX_BISTRO_TRIANGLES="stats", EUGENIX_BISTRO_OCCLUSION="on",
               EUGENIX_VK_PIPELINE_CACHE_DIR=str(folder))
    shots = folder / submission
    shots.mkdir()
    counters = []
    other = []
    for mode in ("off", "on"):
        stats = capture(exe, env, mode)
        if stats is None:
            return False
        other.append(stats[0] - stats[1])
        options = screenshot_options(shots / (mode + ".png"), 83, visual=True, ui=False)
        log = run(exe, env, "--frames", "86", *options)
        counters.append(next(row for row in log.splitlines() if row.startswith("Bistro initial LOD |")))
    if other[0] != other[1]:
        raise RuntimeError(f"Catalog and actual command allocation deltas disagree: {other}")
    diff = difference(exe, shots / "off.png", shots / "on.png", shots / "diff.png", 0, 10)
    print(submission, counters[0], "frame 83", diff, flush=True)
    if diff["changed"] or counters[0] != counters[1]:
        raise RuntimeError("Transient commands changed visible geometry or pixels")
    if submission == "hiz":
        packed, _, _ = capture(exe, env, "packed")
        if packed - stats[0] != stats[2]:
            raise RuntimeError("Catalog delta differs from alias savings")
        capture(exe, env, "on", inspect=True)
    return True


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro buffers ") as directory:
        if not any([check(Path(sys.argv[1]).resolve(), Path(directory), mode) for mode in ("hiz", "taskshader")]):
            sys.exit(77)
