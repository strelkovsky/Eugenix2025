"""Exercise eviction, reallocation and fence safety on the same recorded Bistro tour."""
from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BarrierChecks import run
from PassCullingChecks import settings
from TransientBufferChecks import fields
from Visual import difference
from Workloads import screenshot_options


def verify(log, mode, limit, plans):
    resident = freed = evictions = count = 0
    peak = 0
    active = set()
    for line in log.splitlines():
        if line.startswith("Bistro image cache "):
            cache = fields(line)
            resident += cache["added"]
            peak = max(peak, resident)
            if resident != cache["resident"]:
                raise RuntimeError(f"Incorrect resident bytes at bind {line}")
            active.clear()
        elif line.startswith("Bistro image budget "):
            stats = fields(line)
            count += 1
            if (not line.startswith(f"Bistro image budget {mode} |") or stats["resident"] != resident or
                    stats["active"] > resident or stats["freed"] != freed or stats["evicted"] != evictions or
                    stats["limit"] != limit):
                raise RuntimeError(f"Invalid budget counters {line}")
        elif line.startswith("Bistro image region |"):
            active.add(fields(line)["heap"])
        elif line.startswith("Bistro image eviction |"):
            event = fields(line)
            if (resident <= limit or event["limit"] != limit or event["heap"] in active or
                    not 0 < event["last"] <= event["completed"] <= event["issued"] or
                    event["last"] == event["issued"]):
                raise RuntimeError(f"Unsafe eviction {line}")
            resident -= event["bytes"]
            freed += event["bytes"]
            evictions += 1
            if resident != event["resident"] or resident < event["active"]:
                raise RuntimeError(f"Active memory lost {line}")
    if count != plans or (mode == "off" and evictions):
        raise RuntimeError(f"Unexpected replay or disabled eviction {count} {evictions}")
    print(mode, "peak", peak, "resident", resident, "evictions", evictions, "freed", freed, flush=True)
    return resident, evictions


def compare(exe, root, name, policy, budget, controls, **options):
    folder = root / name
    folder.mkdir()
    env = settings(folder, "direct:deferred", dict(options, dof="tour", ssr="off"))
    env.update(EUGENIX_BISTRO_ALIASING="on", EUGENIX_BISTRO_IMAGE_CACHE=policy,
               EUGENIX_BISTRO_EFFECT_REPLAY=",".join(controls))
    frame = 8 * len(controls) + 83
    results = {}
    for mode in ("off", "fixed"):
        env["EUGENIX_BISTRO_IMAGE_BUDGET"] = "off" if mode == "off" else str(budget)
        shot = screenshot_options(folder / (mode + ".png"), frame, visual=True, ui=False)
        log = run(exe, env, "--frames", str(frame + 3), *shot)
        limit = (1 << 64) - 1 if mode == "off" else budget << 20
        results[mode] = verify(log, mode, limit, len(controls) + 1)
    if results["fixed"][0] >= results["off"][0] or results["fixed"][1] < 2:
        raise RuntimeError(f"No repeated eviction and reuse {results}")
    diff = difference(exe, folder / "off.png", folder / "fixed.png", folder / "diff.png", 0, 10)
    print(name, diff, flush=True)
    if diff["changed"]:
        raise RuntimeError("Evicting idle heaps changed pixels")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro image budget ") as directory:
        exe, root = Path(sys.argv[1]).resolve(), Path(directory)
        compare(exe, root, "native", "auto", 16, ["blur"] * 4, aa="fxaa", motion_blur="off")
        # A limit smaller than the active working set must keep every live range.
        compare(exe, root, "tsr", "auto", 1, ["blur"] * 4, tsr="75", ssgi="spatial", motion_blur="off")
        compare(exe, root, "prefix", "prefix", 28, (["ao"] * 3 + ["bloom"] * 3) * 2,
                tsr="75", ssgi="spatial", motion_blur="cinema")
