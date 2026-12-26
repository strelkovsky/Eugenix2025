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
    pool, = records(log, f"Bistro image pool {mode} |")
    memory = records(log, "GPU lifetime: frame=8 ")[0]
    if memory["untracked"] or memory["omitted"] or pool["resident"] != pool["bytes"]:
        raise RuntimeError(f"Incomplete catalog or unexpected cache growth {memory} {pool}")

    frame = log.split("GPU lifetime: frame=8 ")[1]
    bindings = {name: tuple(map(int, values)) for name, *values in re.findall(
        r"  Lifetime (.+?) nodes=.*?allocation=(\d+) shared=(\d+) offset=(\d+) binding=(\d+)", frame)}
    aliases = dict(re.findall(r"Bistro image alias \| (.+?) \+ ([^\r\n]+)", log))
    regions = re.findall(r"Bistro image region \| (.+?) \| heap=(\d+) offset=(\d+) bytes=(\d+)", log)
    heaps = defaultdict(list)
    ids = {}
    for owner, heap, offset, size in regions:
        offset, size = int(offset), int(size)
        alloc, shared, start, length = bindings[owner]
        if not alloc or start != offset or not length or bool(shared) != (owner in aliases):
            raise RuntimeError(f"Incorrect region for {owner} {bindings[owner]}")
        if owner in aliases:
            other, paired, base, n = bindings[aliases[owner]]
            if not paired or not n or other != alloc or base != start:
                raise RuntimeError(f"Alias outside its owner's region {owner}")
            length = max(length, n)
        if length != size or ids.setdefault(heap, alloc) != alloc:
            raise RuntimeError(f"Incorrect heap or size for {owner}")
        heaps[alloc].append((offset, offset + size))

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
    return pool, memory["catalog"], aliases


def check(exe, root, name, case, **options):
    shots = root / name
    shots.mkdir()
    env = settings(root, case, dict(options, dof="tour", motion_blur="cinema"))
    env["EUGENIX_BISTRO_ALIASING"] = "on"
    before, catalog, pairs = measure(exe, env, "pairs")
    after, packed, aliases = measure(exe, env, "auto")
    if before["heaps"] != before["blocks"] or after["heaps"] >= before["heaps"]:
        raise RuntimeError(f"No reduction in allocations {before} {after}")
    if aliases != pairs or any(before[k] != after[k] for k in ("images", "blocks", "saved")):
        raise RuntimeError("Heap packing changed the lifetime plan")
    if after["bytes"] - before["bytes"] != after["padding"] or packed - catalog != after["padding"]:
        raise RuntimeError("Catalog size does not match heap padding")
    for mode in ("pairs", "auto"):
        env["EUGENIX_BISTRO_IMAGE_POOL"] = mode
        run(exe, env, "--frames", "86", *screenshot_options(shots / (mode + ".png"), 83, visual=True, ui=False))
    diff = difference(exe, shots / "pairs.png", shots / "auto.png", shots / "diff.png", 0, 10)
    print(name, "frame 83", diff, flush=True)
    if diff["changed"]:
        raise RuntimeError("Packing changed rendered pixels")
    if name == "tsr":
        pin, _, pinned = measure(exe, env, "auto", "--inspect", "Motion neighbors")
        if not pin["pinned"] or "Motion neighbors" in pinned or "Motion neighbors" in pinned.values():
            raise RuntimeError("Inspector preview may be overwritten")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro heap ") as directory:
        exe, root = Path(sys.argv[1]).resolve(), Path(directory)
        check(exe, root, "native", "direct:deferred", ssr="off", ssgi="spatial")
        check(exe, root, "tsr", "direct:compute", tsr="67", ssgi="temporal")
