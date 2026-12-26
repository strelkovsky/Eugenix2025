"""Verify actual image bindings, allocation counts and exact pixels with and without heap packing."""
from collections import defaultdict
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


def measure(exe, env, mode, *options):
    env["EUGENIX_BISTRO_IMAGE_POOL"] = mode
    log = run(exe, env, "--frames", "12", "--lifetimes", "--sync", *options)
    return measure_log(log, mode)


def measure_log(log, mode):
    pool, = records(log, f"Bistro image pool {mode} |")
    memory = records(log, "GPU lifetime: frame=8 ")[0]
    if memory["untracked"] or memory["omitted"] or pool["resident"] != pool["bytes"]:
        raise RuntimeError(f"Incomplete catalog or unexpected cache growth {memory} {pool}")

    frame = log.split("GPU lifetime: frame=8 ")[1]
    bindings = {name: tuple(map(int, values)) for name, *values in re.findall(
        r"  Lifetime (.+?) nodes=.*?allocation=(\d+) shared=(\d+) offset=(\d+) binding=(\d+)", frame)}
    groups = [line.split(" | ")[1].split(" + ") for line in log.splitlines() if line.startswith("Bistro image alias | ")]
    aliases = {group[0]: group[1:] for group in groups}
    regions = re.findall(r"Bistro image region \| (.+?) \| heap=(\d+) offset=(\d+) bytes=(\d+) members=(\d+)", log)
    heaps = defaultdict(list)
    ids = {}
    seen = set()
    saved = 0
    for owner, heap, offset, size, count in regions:
        offset, size = int(offset), int(size)
        alloc = bindings[owner][0]
        members = [owner, *aliases.get(owner, [])]
        if len(members) != int(count) or ids.setdefault(heap, alloc) != alloc:
            raise RuntimeError(f"Incorrect heap or member count for {owner}")
        lengths = []
        for name in members:
            actual, shared, start, length = bindings[name]
            if (not actual or actual != alloc or start != offset or not length or
                    bool(shared) != (len(members) > 1) or name in seen):
                raise RuntimeError(f"Incorrect region for {name} {bindings[name]}")
            seen.add(name)
            lengths.append(length)
        if max(lengths) != size:
            raise RuntimeError(f"Incorrect size for {owner}")
        saved += sum(lengths) - size
        heaps[alloc].append((offset, offset + size))
    largest = max(map(len, groups), default=int(bool(regions)))
    if pool["groups"] != len(groups) or pool["largest"] != largest:
        raise RuntimeError(f"Incorrect group statistics {pool} {groups}")
    if len(seen) != pool["images"] or saved != pool["saved"] or len(groups) != len(aliases):
        raise RuntimeError(f"Image count or alias savings disagree with bindings {pool} {groups}")

    if len(heaps) != pool["heaps"] or len(ids) != len(heaps) or len(regions) != pool["blocks"]:
        raise RuntimeError(f"Heap counts disagree with Vulkan IDs {pool} {heaps}")
    padding = total = 0
    for intervals in heaps.values():
        end = 0
        for start, stop in sorted(intervals):
            if start < end:
                raise RuntimeError(f"Overlapping regions {intervals}")
            padding += start - end
            end = stop
        total += end
    if padding != pool["padding"] or total != pool["bytes"]:
        raise RuntimeError(f"Incorrect size or alignment padding {total} {padding} {pool}")
    print(mode, memory["catalog"], pool, dict(heaps), flush=True)
    return pool, memory["catalog"], groups


def check(exe, root, name, case, **options):
    shots = root / name
    shots.mkdir()
    env = settings(root, case, dict(options, dof="tour", motion_blur="cinema"))
    env["EUGENIX_BISTRO_ALIASING"] = "on"
    before, catalog, pairs = measure(exe, env, "pairs")
    after, packed, aliases = measure(exe, env, "packed")
    if before["heaps"] != before["blocks"] or after["heaps"] >= before["heaps"]:
        raise RuntimeError(f"No reduction in allocations {before} {after}")
    if aliases != pairs or any(before[k] != after[k] for k in ("images", "blocks", "saved")):
        raise RuntimeError("Heap packing changed the lifetime plan")
    if after["bytes"] - before["bytes"] != after["padding"] or packed - catalog != after["padding"]:
        raise RuntimeError("Catalog size does not match heap padding")
    for mode in ("pairs", "packed"):
        env["EUGENIX_BISTRO_IMAGE_POOL"] = mode
        run(exe, env, "--frames", "86", *screenshot_options(shots / (mode + ".png"), 83, visual=True, ui=False))
    diff = difference(exe, shots / "pairs.png", shots / "packed.png", shots / "diff.png", 0, 10)
    print(name, "frame 83", diff, flush=True)
    if diff["changed"]:
        raise RuntimeError("Packing changed rendered pixels")
    if name == "tsr":
        pin, _, pinned = measure(exe, env, "packed", "--inspect", "Motion neighbors")
        if not pin["pinned"] or any("Motion neighbors" in group for group in pinned):
            raise RuntimeError("Inspector preview may be overwritten")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro heap ") as directory:
        exe, root = Path(sys.argv[1]).resolve(), Path(directory)
        check(exe, root, "native", "direct:deferred", ssr="off", ssgi="spatial")
        check(exe, root, "tsr", "direct:compute", tsr="67", ssgi="temporal")
