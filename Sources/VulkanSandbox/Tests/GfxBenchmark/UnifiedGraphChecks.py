"""Compare the frame-wide schedule and the split graphs at the same camera sample."""
from pathlib import Path
import re
import sys
import tempfile

sys.dont_write_bytecode = True
from BarrierChecks import run
from PerformanceTuning import environment
from TransientBufferChecks import fields
from Visual import difference
from Workloads import screenshot_options


def records(log, label):
    return [fields(line) for line in log.splitlines() if line.startswith(label)]


def check(exe, folder, case, pyramid, shadows):
    submission = case.split(":")[0]
    shots = folder / submission
    shots.mkdir()
    env = environment(case, lighting="pbr", shadows=shadows, aa="taa", exposure="auto",
                      ssr="on", ssgi="temporal", bloom="lens", dof="tour", motion_blur="cinema")
    env["EUGENIX_BISTRO_PASSES"] = "grouped"
    env.update(EUGENIX_BISTRO_LAYOUTS="local", EUGENIX_BISTRO_BARRIERS="batched", EUGENIX_BISTRO_PYRAMID=pyramid,
               EUGENIX_BISTRO_OCCLUSION="on", EUGENIX_BISTRO_TRIANGLES="stats",
               EUGENIX_VK_PIPELINE_CACHE_DIR=str(folder))
    stats = {}
    for mode in ("split", "unified"):
        env["EUGENIX_BISTRO_GRAPH"] = mode
        log = run(exe, env, "--frames", "12", "--lifetimes", "--sync")
        if (f"Bistro {submission} unavailable" in log or "Bistro auto exposure unavailable" in log or
                (submission != "direct" and "Bistro GPU indirect unavailable" in log)):
            return False
        frame = log.split("GPU lifetime: frame=8 ")[-1]
        memory = fields(frame.splitlines()[0])
        sync, = records(log, "GPU sync steady:")
        if memory["omitted"] or memory["untracked"] or sync["omitted"] or sync["limited"] or sync["review"]:
            raise RuntimeError(log[-3000:])
        plans = records(log, "Bistro unified plan |")
        if f"Bistro frame graph {mode}" not in log or len(plans) != int(mode == "unified"):
            raise RuntimeError(f"Unexpected schedule or repeated compilation {plans}")
        pools = records(log, "Bistro buffer pool |")
        if submission == "direct":
            if pools:
                raise RuntimeError("Direct draws allocated indirect commands")
        else:
            if len(pools) != 2 or {p["frameSlot"] for p in pools} != {0, 1}:
                raise RuntimeError(f"Unexpected frame pools {pools}")
            if mode == "unified":
                spans = re.findall(r"Lifetime (?:Indirect commands|Gathered commands|Exposure histogram) "
                                   r"nodes=(\d+)\.\.(\d+) .*allocation=(\d+) shared=1", frame)
                if len(spans) != 3 or len({s[2] for s in spans}) != 1:
                    raise RuntimeError(f"Missing frame-wide allocation {spans}")
                if any(int(s[1]) >= int(spans[-1][0]) for s in spans[:-1]):
                    raise RuntimeError(f"Histogram overlaps live commands {spans}")
        stats[mode] = (memory["catalog"], sync["global"], pools)
        print(case, mode, plans, "catalog", memory["catalog"], "global", sync["global"],
              "calls", sync["calls2"], pools[:1], flush=True)
        options = screenshot_options(shots / (mode + ".png"), 83, visual=True, ui=False)
        run(exe, env, "--frames", "86", *options)

    before, after = stats["split"], stats["unified"]
    if submission == "hiz":
        log = run(exe, env, "--frames", "12", "--inspect", "Gathered commands")
        pinned = records(log, "Bistro buffer pool |")
        if (len(pinned) != 2 or any(not p["pinned"] or p["handoffs"] or p["saved"] for p in pinned)
                or "GPU inspector: Gathered commands" not in log):
            raise RuntimeError(f"Command inspection did not prevent aliasing {pinned}")
    if after[1] >= before[1]:
        raise RuntimeError("Expected scoped exposure barriers")
    for a, b in zip(before[2], after[2]):
        if b["buffers"] != a["buffers"] + 1 or b["handoffs"] != a["handoffs"] + 1:
            raise RuntimeError(f"Missing histogram handoff {a} -> {b}")
        if b["bytes"] > a["bytes"] or after[0] >= before[0]:
            raise RuntimeError(f"No memory saved {stats}")
    diff = difference(exe, shots / "split.png", shots / "unified.png", shots / "diff.png", 0, 10)
    print(case, "frame 83", diff, flush=True)
    if diff["changed"]:
        raise RuntimeError("Unified graph changed rendered pixels")
    return True


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro unified ") as directory:
        cases = [("hiz:deferred", "mips", "pcss"), ("taskshader:compute", "spd", "checkerboard"),
                 ("direct:forward", "mips", "pcss")]
        if not any([check(Path(sys.argv[1]).resolve(), Path(directory), *case) for case in cases]):
            sys.exit(77)
