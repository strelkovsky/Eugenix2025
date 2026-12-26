"""Exercise cache growth, new alias views and repeat visits without a resize."""
from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BarrierChecks import run
from PassCullingChecks import settings
from UnifiedGraphChecks import records
from Visual import difference
from Workloads import screenshot_options


def capture(exe, root, mode, native):
    folder = root / (mode + ("-native" if native else "-tsr"))
    folder.mkdir()
    shot = folder / "warm.png"
    options = (dict(aa="fxaa", ssr="off", dof="tour", motion_blur="off")
               if native else dict(tsr="75", dof="tour", motion_blur="cinema", ssr="off", ssgi="spatial"))
    env = settings(root, "direct:deferred", options)
    cycle = ["ao"] * 3 + ["bloom"] * 3
    actions = cycle * 2 + ["ao", "ao"]
    env.update(EUGENIX_BISTRO_ALIASING="on", EUGENIX_BISTRO_IMAGE_CACHE=mode, EUGENIX_BISTRO_IMAGE_BUDGET="off",
               EUGENIX_BISTRO_EFFECT_REPLAY=",".join(actions))
    # Each control restarts the tour. Capture frame 83 of the final spatial GTAO run.
    frame = 8 * len(actions) + 83
    log = run(exe, env, "--frames", str(frame + 3), *screenshot_options(shot, frame, visual=True, ui=False))
    pools = records(log, "Bistro image pool auto |")
    cache = records(log, f"Bistro image cache {mode} |")
    if len(pools) != len(actions) + 1 or len(cache) != len(pools):
        raise RuntimeError("Unexpected number of cache plans")
    total = 0
    for i, (pool, event) in enumerate(zip(pools, cache)):
        total += event["added"]
        if (event["resident"] != total or pool["resident"] != total or pool["bytes"] > total or
                event["reused"] > pool["blocks"] or event["hits"] + event["extended"] > pool["images"]):
            raise RuntimeError(f"Inconsistent heap accounting {pool} {event}")
        if i > len(cycle) and (event["added"] or event["extended"] or event["hits"] != pool["images"]):
            raise RuntimeError(f"Second visit should reuse all views {event}")
    print(folder.name, "resident", total, "initial", cache[0]["added"], "extended", sum(e["extended"] for e in cache),
          flush=True)
    return shot, pools, cache


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro cache ") as directory:
        exe, root = Path(sys.argv[1]).resolve(), Path(directory)
        for native in (False, True):
            old, before, prefix = capture(exe, root, "prefix", native)
            new, after, reuse = capture(exe, root, "auto", native)
            for a, b in zip(before, after):
                if any(a[k] != b[k] for k in ("images", "blocks", "groups", "largest")):
                    raise RuntimeError("Cache policy changed the lifetime groups")
            if (before[0]["resident"] != after[0]["resident"] or before[-1]["resident"] <= after[-1]["resident"] or
                    not any(e["extended"] for e in reuse) or (not native and any(e["added"] for e in reuse[1:]))):
                raise RuntimeError(f"Expected reuse in warm cache {prefix} vs {reuse}")
            diff = difference(exe, old, new, new.parent / "diff.png", 0, 10)
            print("warm cache", new.parent.name, diff, flush=True)
            if diff["changed"]:
                raise RuntimeError("Warm cache changed rendered pixels")
