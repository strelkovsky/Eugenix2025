"""Cross-pool budget accounting for a replay of Meshlets, MDI and ambient occlusion."""
from pathlib import Path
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
        shot = root / (policy + ".png")
        log = run(exe, env, "--frames", str(frame + 3), *screenshot_options(shot, frame, visual=True, ui=False))
        if "Bistro meshlets unavailable" in log or "Bistro GPU indirect unavailable" in log:
            sys.exit(77)
        rows = verify(log, policy)
        verify_profile(log, rows[-1], frame + 3)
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
