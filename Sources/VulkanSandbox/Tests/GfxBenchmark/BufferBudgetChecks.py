"""Replay submission changes with two fenced slots and verify exact reuse, eviction and pixels."""
from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BarrierChecks import run
from PassCullingChecks import settings
from TransientBufferChecks import fields
from Visual import difference
from Workloads import screenshot_options


def verify(log, policy, actions):
    mode = "off" if policy == "off" else "fixed"
    limit = (1 << 64) - 1 if mode == "off" else int(policy) << 20
    active = [0, 0]
    retired = {}
    snapshots = []
    resident = freed = evictions = hits = 0
    pending = None
    size = 0
    for line in log.splitlines():
        if not line.startswith(("Bistro buffer eviction |", "Bistro buffer budget ", "Bistro buffer pool |")):
            continue
        slot = len(snapshots) % 2
        if not pending and active[slot]:
            retired[len(snapshots) // 2 * 8 + slot - 1] = active[slot]
            active[slot] = 0
        if line.startswith("Bistro buffer eviction |"):
            event = fields(line)
            # Controls occur every eight frames. Only the reacquired slot can
            # retire its old set. The other slot must still be accounted for.
            if (not retired or event["last"] != min(retired) or retired[event["last"]] != event["bytes"] or
                    event["limit"] != limit or
                    event["active"] != active[1 - slot] or event["bytes"] > resident - event["active"]):
                raise RuntimeError(f"Evicted a protected set: {line}")
            del retired[event["last"]]
            resident -= event["bytes"]
            freed += event["bytes"]
            evictions += 1
            if event["resident"] != resident:
                raise RuntimeError(f"Incorrect eviction accounting: {line}")
            continue
        elif line.startswith("Bistro buffer budget "):
            row = fields(line)
            if (pending or not line.startswith(f"Bistro buffer budget {mode} |") or row["limit"] != limit or
                    row["frameSlot"] != len(snapshots) % 2 or row["evicted"] != evictions or row["freed"] != freed or
                    row["created"] + row["reused"] + row["released"] != 1):
                raise RuntimeError(f"Invalid budget transition: {line}")
            pending = row
            if not row["released"]:
                continue
            size = 0
        else:
            pool = fields(line)
            if not pending or pending["frameSlot"] != pool["frameSlot"] or not pool["bytes"]:
                raise RuntimeError(f"Unmatched pool: {line}")
            size = pool["bytes"]

        if pending["reused"]:
            newest = max((key for key, value in retired.items() if value == size), default=None)
            if newest is None:
                raise RuntimeError("Reused an unavailable set")
            del retired[newest]
        active[slot] = size
        resident += size * pending["created"]
        hits += pending["reused"]
        if (pending["active"] != sum(active) or pending["resident"] != resident or
                pending["idle"] != resident - sum(active) or pending["idle"] != sum(retired.values()) or
                pending["hits"] != hits or
                (resident > limit and pending["idle"])):
            raise RuntimeError(f"Invalid resident or active bytes {pending}")
        snapshots.append(pending)
        pending = None

    if pending or len(snapshots) != 2 * (1 + len(actions)):
        raise RuntimeError(f"Incomplete replay: {snapshots}")
    for action, state in zip(actions, snapshots[3::2]):
        if (action == "direct") != (state["active"] == 0):
            raise RuntimeError(f"Unexpected active set for {action}: {state}")
    if mode == "off" and (evictions or hits != len(actions)):
        raise RuntimeError("Warm replay should reuse all previous sets")
    if limit == 0 and (hits or evictions != 4):
        raise RuntimeError("Zero budget must release both idle slots on each transition to direct")
    if len(actions) == 6 and snapshots[0]["active"] + snapshots[3]["active"] <= limit < snapshots[1]["active"] and hits != 2:
        raise RuntimeError("Expected one cached meshlet set per cycle")
    if 0 < limit < snapshots[1]["active"] and not evictions:
        raise RuntimeError("Oversized retired sets remained resident")
    print(policy, "initial", snapshots[1]["resident"], "after switch", snapshots[3]["resident"],
          "hits", hits, "evicted", evictions, "freed", freed, flush=True)


def check(exe, root, submission, graph, actions, policies):
    folder = root / graph
    folder.mkdir()
    env = settings(folder, submission + ":deferred", dict(aa="fxaa", ssr="off", exposure="auto"))
    env.update(EUGENIX_BISTRO_ALIASING="on", EUGENIX_BISTRO_GRAPH=graph,
               EUGENIX_BISTRO_BUFFER_POOL="on", EUGENIX_BISTRO_EFFECT_REPLAY=",".join(actions))
    frame = 8 * len(actions) + 83
    for policy in policies:
        env["EUGENIX_BISTRO_BUFFER_BUDGET"] = policy
        shot = folder / (policy + ".png")
        log = run(exe, env, "--frames", str(frame + 3), *screenshot_options(shot, frame, visual=True, ui=False))
        if f"Bistro {submission} unavailable" in log or "Bistro GPU indirect unavailable" in log:
            return False
        verify(log, policy, actions)
        if policy != "off":
            diff = difference(exe, folder / "off.png", shot, folder / f"diff-{policy}.png", 0, 10)
            print(graph, policy, diff, flush=True)
            if diff["changed"]:
                raise RuntimeError("Buffer budget changed the rendered image")
    return True


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro buffer budget ") as directory:
        exe, root = Path(sys.argv[1]).resolve(), Path(directory)
        if not check(exe, root, "mdi", "split", ["direct", "restore"] * 2, ["off", "0"]):
            sys.exit(77)
        check(exe, root, "meshlets", "unified", ["mdi", "direct", "restore"] * 2, ["off", "4", "1"])
