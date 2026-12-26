"""Cross-pool budget accounting for a replay of Meshlets, MDI and ambient occlusion."""
from pathlib import Path
import shlex
import sys
import tempfile

sys.dont_write_bytecode = True
from BarrierChecks import run
from PassCullingChecks import settings
from TransientBufferChecks import fields
from Visual import difference
from Workloads import screenshot_options


def verify(log, policy):
    images = buffers = peak = freed = 0
    image_active = buffer_active = 0
    releases = []
    snapshots = []
    for line in log.splitlines():
        if line.startswith("Bistro image cache "):
            images += fields(line)["added"]
        elif line.startswith("Bistro image budget "):
            image_active = fields(line)["active"]
        elif line.startswith("Bistro buffer budget "):
            row = fields(line)
            buffers, buffer_active = row["resident"], row["active"]
        elif line.startswith(("Bistro image eviction |", "Bistro buffer eviction |")):
            event = fields(line)
            kind = line.split()[1]
            if kind == "image":
                if not event["last"] <= event["completed"] < event["issued"]:
                    raise RuntimeError(f"Image still in flight: {line}")
                images -= event["bytes"]
            freed += event["bytes"]
            releases.append((kind, event["last"]))
        elif line.startswith("Bistro graph memory "):
            row = fields(line)
            mode = policy if not policy.isdigit() else "fixed"
            if not line.startswith(f"Bistro graph memory {mode} |"):
                raise RuntimeError(f"Unexpected mode: {line}")
            if mode == "fixed" and row["limit"] != int(policy) << 20:
                raise RuntimeError(f"Incorrect fixed limit: {line}")
            if mode == "auto" and row["limit"] > 72 << 20:
                raise RuntimeError(f"Excessive automatic budget: {line}")
            if mode == "off" and row["limit"] != (1 << 64) - 1:
                raise RuntimeError(f"Expected independent budgets: {line}")
            peak = max(peak, images + buffers)
            expected = dict(images=images, buffers=buffers, resident=images + buffers, active=image_active + buffer_active,
                            imageActive=image_active, bufferActive=buffer_active, peak=peak, freed=freed,
                            evicted=len(releases), over=max(0, images + buffers - row["limit"]))
            if (any(row[k] != v for k, v in expected.items()) or images < image_active or buffers < buffer_active):
                raise RuntimeError(f"Incorrect totals: {row} vs {expected}")
            snapshots.append(row)
    if not snapshots or not snapshots[-1]["bufferActive"] or not snapshots[-1]["imageActive"]:
        raise RuntimeError("Missing either managed pool")
    final = snapshots[-1]
    if policy.isdigit() and final["resident"] > max(final["limit"], final["active"]):
        raise RuntimeError("Unnecessary retained memory after all fences completed")
    if policy == "1" and (not final["over"] or {kind for kind, _ in releases} != {"image", "buffer"}):
        raise RuntimeError("Expected protected active sets and eviction from both pools")
    print(policy, "peak", peak, "final", final["resident"], "active", final["active"], "released", releases, flush=True)
    return snapshots


def verify_profile(log, final, frames):
    profiles = [fields(line) for line in log.splitlines() if line.startswith("Bistro graph profile |")]
    if len(profiles) != 1:
        raise RuntimeError(f"Expected one graph profile: {profiles}")
    profile = profiles[0]
    for key in ("resident", "active", "peak"):
        if profile[key] != final[key]:
            raise RuntimeError(f"Block history differs from manager: {key} {profile} vs {final}")
    if (profile["frames"] != frames or profile["history"] != min(frames, 600) or
            not 1 < profile["maps"] < frames or not 0 < profile["events"] <= 128 or
            profile["allocated"] - profile["evicted"] - profile["reset"] != profile["resident"] or
            profile["evicted"] != final["freed"] or profile["evictions"] != final["evicted"] or
            profile["allocations"] - profile["evictions"] != profile["blocks"] or profile["reset"]):
        raise RuntimeError(f"Inconsistent frame history: {profile}")
    print("profile", profile, flush=True)


def heap_reports(log):
    reports = [fields(line) for line in log.splitlines() if line.startswith("Bistro graph heaps |")]
    for h in reports:
        if (h["active"] != h["covered"] + h["unused"] or h["unknown"] or
                h["repack"] > h["idleRegions"] + h["slack"] + h["padding"] or
                h["idleRegions"] + h["slack"] + h["padding"] > h["unused"]):
            raise RuntimeError(f"Inconsistent heap accounting: {h}")
    return reports


def verify_captures(folder, snapshots, reports):
    captures = sorted(folder.glob("*.rgmem"))
    if len(captures) != 3:
        raise RuntimeError(f"Expected three memory captures, got {captures}")
    session = None
    for path, number, mode in zip(captures, (2, 26, 42), ("meshlets", "mdi", "meshlets")):
        lines = path.read_text().splitlines()
        tag, run, frame, width, height, slots = lines[1].split()
        if (lines[0] != "BistroGraphMemory 3" or tag != "frame" or int(frame) != number or
                (session and session != run) or int(slots) != 2 or not int(width) or not int(height) or
                lines[2].split()[:3] != ["scene", mode, "deferred"]):
            raise RuntimeError(f"Incorrect capture context: {lines[:3]}")
        session = run
        stats = next(row for row in reversed(snapshots) if row["frame"] <= number)
        keys = ("limit", "images", "buffers", "imageActive", "bufferActive", "evicted", "freed")
        if list(map(int, lines[3].split()[1:8])) != [stats[key] for key in keys]:
            raise RuntimeError(f"Captured totals differ from the selected frame: {lines[3]} {stats}")
        blocks = []
        active = set()
        covered = idle = slack = padding = repack = 0
        records = iter(lines[5:])
        for line in records:
            block = line.split()
            blocks.append(block)
            kind, _, size, state, _, count, owners, regions = block
            if count != regions or int(regions) == 0:
                raise RuntimeError(f"Incomplete physical layout: {line}")
            layout = []
            cursor = 0
            for _ in range(int(regions)):
                tag, start, capacity, alignment = next(records).split()
                start, capacity, alignment = int(start), int(capacity), int(alignment)
                if (tag != "region" or capacity <= 0 or alignment <= 0 or start % alignment or
                        (start < cursor if kind == "image" else start != 0)):
                    raise RuntimeError(f"Incorrect physical layout: {line}")
                layout.append((start, capacity, alignment))
                cursor = (start if kind == "image" else cursor) + capacity
            if cursor != int(size):
                raise RuntimeError(f"Unexpected allocation size: {line}")
            if int(owners) < 1:
                raise RuntimeError(f"Missing last bindings: {line}")
            intervals = [[] for _ in layout]
            for _ in range(int(owners)):
                tag, allocation, offset, length, first, last, name, begin, end = shlex.split(next(records))
                if (tag != "binding" or not 0 <= int(allocation) < (1 if kind == "image" else int(count)) or
                        not 0 <= int(first) <= int(last) or not name or not begin or not end or
                        int(offset) < 0 or int(length) <= 0):
                    raise RuntimeError(f"Invalid binding for {line}")
                index = int(allocation) if kind == "buffer" else next(i for i, r in enumerate(layout) if r[0] == int(offset))
                lo = int(offset) - layout[index][0]
                hi = lo + int(length)
                if hi > layout[index][1]:
                    raise RuntimeError(f"Binding outside region: {line}")
                intervals[index].append((lo, hi))
                if state == "active":
                    active.add((name, begin, end))
            if state == "active":
                packed = 0
                for (_, capacity, alignment), uses in zip(layout, intervals):
                    cuts = sorted({point for pair in uses for point in pair})
                    used = sum(y - x for x, y in zip(cuts, cuts[1:]) if any(a <= x < b for a, b in uses))
                    covered += used
                    if kind == "image":
                        if used:
                            slack += capacity - used
                            packed = ((packed + alignment - 1) // alignment) * alignment + used
                        else:
                            idle += capacity
                if kind == "image":
                    padding += int(size) - sum(r[1] for r in layout)
                    repack += int(size) - packed
        report = next(h for h in reports if h["frame"] == number)
        measured = dict(active=stats["active"], covered=covered, idleRegions=idle, slack=slack,
                        padding=padding, repack=repack, projected=stats["imageActive"])
        if any(report[k] != value for k, value in measured.items()):
            raise RuntimeError(f"Heap metrics differ from snapshot: {report} vs {measured}")
        print("heaps", report, flush=True)
        expected = {("DOF packed", "DOF prefilter", "Bokeh"), ("DOF far", "Bokeh", "DOF resolve"),
                    ("Histogram", "Histogram", "Exposure")}
        if not expected <= active:
            raise RuntimeError(f"Missing compiled lifetimes: {expected - active}")
        if int(lines[4].split()[1]) != len(blocks) or len({tuple(row[:2]) for row in blocks}) != len(blocks):
            raise RuntimeError(f"Incorrect block count or repeated ID in {path}")
        for kind in ("image", "buffer"):
            sizes = [(int(row[2]), row[3]) for row in blocks if row[0] == kind]
            if (sum(size for size, _ in sizes) != stats[kind + "s"] or
                    sum(size for size, state in sizes if state == "active") != stats[kind + "Active"]):
                raise RuntimeError(f"Incorrect {kind} block totals in {path}")
        print("snapshot", frame, mode, len(blocks), "blocks", stats["resident"], "bytes", flush=True)


def check(exe, root):
    env = settings(root, "meshlets:deferred", dict(tsr="75", ssgi="spatial", motion_blur="cinema",
                                                  dof="tour", ssr="off", exposure="auto"))
    # Select the prefix matcher to retain multiple image heaps across AO changes.
    actions = ["mdi", "ao", "ao", "ao", "restore"]
    env.update(EUGENIX_BISTRO_ALIASING="on", EUGENIX_BISTRO_IMAGE_CACHE="prefix",
               EUGENIX_BISTRO_EFFECT_REPLAY=",".join(actions))
    frame = 8 * len(actions) + 83
    for policy in ("off", "auto", "52", "1"):
        env["EUGENIX_BISTRO_GRAPH_BUDGET"] = policy
        if policy == "52":
            folder = root / "Saved captures"
            env.update(EUGENIX_BISTRO_MEMORY_CAPTURE="2,26,42", EUGENIX_BISTRO_MEMORY_DIR=str(folder))
        else:
            env.pop("EUGENIX_BISTRO_MEMORY_CAPTURE", None)
        shot = root / (policy + ".png")
        log = run(exe, env, "--frames", str(frame + 3), *screenshot_options(shot, frame, visual=True, ui=False))
        if "Bistro meshlets unavailable" in log or "Bistro GPU indirect unavailable" in log:
            sys.exit(77)
        rows = verify(log, policy)
        verify_profile(log, rows[-1], frame + 3)
        reports = heap_reports(log)
        if (not reports or reports[-1]["active"] != rows[-1]["active"] or
                reports[-1]["cached"] + reports[-1]["pending"] != rows[-1]["resident"] - rows[-1]["active"]):
            raise RuntimeError(f"Invalid final heap report: {reports}")
        if policy == "52":
            verify_captures(folder, rows, reports)
        if policy == "off":
            reference = rows[-1]
            continue
        if policy == "52" and reference["resident"] > 52 << 20 and reference["active"] < 52 << 20:
            if rows[-1]["resident"] >= reference["resident"] or not rows[-1]["evicted"]:
                raise RuntimeError("Combined pressure did not reclaim memory")
        diff = difference(exe, root / "off.png", shot, root / f"diff-{policy}.png", 0, 10)
        print(policy, diff, flush=True)
        if diff["changed"]:
            raise RuntimeError("Cross-pool eviction changed the rendered image")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro graph memory ") as directory:
        check(Path(sys.argv[1]).resolve(), Path(directory))
