"""Check reachability, actual recorded work, output and GPU timestamps in Bistro."""
from pathlib import Path
import re
import sys
import tempfile

sys.dont_write_bytecode = True
from BarrierChecks import run
from PerformanceTuning import environment
from SubresourceChecks import counters
from UnifiedGraphChecks import records
from Visual import difference
from Workloads import screenshot_options


def settings(folder, case, options):
    args = dict(lighting="pbr", ibl="on", aa="taa", exposure="manual", shadows="pcss", contacts="on",
                ao="temporal", ssr="on", temporal_ssr="on", ssgi="off", bloom="lens", dof="off", motion_blur="off")
    args.update(options)
    env = environment(case, **args)
    env.update(EUGENIX_BISTRO_GRAPH="unified", EUGENIX_BISTRO_BARRIERS="batched",
               EUGENIX_VK_PIPELINE_CACHE_DIR=str(folder))
    return env


def compare(exe, folder, name, case="direct:deferred", *, ao_view=False, local=False, **options):
    env = settings(folder, case, options)
    env["EUGENIX_BISTRO_AO_VIEW"] = "on" if ao_view else "off"
    env["EUGENIX_BISTRO_LAYOUTS"] = "local" if local else "auto"
    shots = folder / name
    shots.mkdir()
    stats = {}
    for mode in ("off", "on"):
        env["EUGENIX_BISTRO_PASS_CULLING"] = mode
        log = run(exe, env, "--frames", "12", "--sync", "--lifetimes")
        if "Bistro SSR unavailable" in log and name == "mask":
            return
        plan, = records(log, f"Bistro pass culling {mode} |")
        skipped = [line.rsplit(" ", 1)[0].removeprefix("Bistro culled | ")
                   for line in log.splitlines() if line.startswith("Bistro culled | ")]
        if plan["culled"] != len(skipped) or plan["declared"] != plan["live"] + len(skipped):
            raise RuntimeError(f"Inconsistent plan {plan} {skipped}")
        if mode == "off" and skipped:
            raise RuntimeError("Reference graph was pruned")
        sync = counters(log, "GPU sync steady:")
        memory = records(log, "GPU lifetime: frame=8 ")[0]
        if memory["untracked"] or memory["omitted"] or sync["omitted"]:
            raise RuntimeError(f"Incomplete telemetry {memory} {sync}")
        stats[mode] = plan, sync, memory
        print(name, mode, "live", plan["live"], "nodes", memory["nodes"], "images", sync["images"],
              "calls", sync["calls2"], "skipped", skipped, flush=True)
        run(exe, env, "--frames", "86", *screenshot_options(shots / (mode + ".png"), 83, visual=True, ui=False))

    (full, before, previous), (live, after, current) = stats["off"], stats["on"]
    if full["declared"] != live["declared"] or after["review"] > before["review"]:
        raise RuntimeError(f"Different recipes or additional hazards in {name}")
    if name == "scene":
        if skipped or current["nodes"] != previous["nodes"] or after["images"] != before["images"]:
            raise RuntimeError("Normal rendering changed")
    else:
        if skipped.count("Classic") != 4 or current["nodes"] >= previous["nodes"] or after["images"] >= before["images"]:
            raise RuntimeError(f"Unused work was recorded in {name}")
        if ("Atmosphere" in skipped) == (name in ("ao", "volume")):
            raise RuntimeError(f"Wrong atmosphere dependency in {name}")
        if name == "mask" and "SSR trace" in skipped or name == "contacts" and "Contact shadows" in skipped:
            raise RuntimeError(f"Missing mask producer in {name}")
    diff = difference(exe, shots / "off.png", shots / "on.png", shots / "diff.png", 0, 10)
    print(name, "frame 83", diff, flush=True)
    if diff["changed"]:
        raise RuntimeError(f"Pass culling changed {name}")


def profile(exe, folder):
    env = settings(folder, "direct:deferred", {})
    env.update(EUGENIX_BISTRO_PASS_CULLING="on", EUGENIX_BISTRO_AO_VIEW="on")
    log = run(exe, env, "--frames", "664")
    if "Bistro GPU passes: N/A" in log and " | GPU " not in log:
        return
    row = re.search(r"Bistro GPU passes [(]600 frames[)](.*)", log)
    if not row or "GTAO horizons" not in row[1] or any(label in row[1] for label in ("SSR", "Bloom", "Deferred lighting")):
        raise RuntimeError(f"Incorrect timestamps after culling {row}")
    print(row[0], flush=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro pass culling ") as directory:
        exe, root = Path(sys.argv[1]).resolve(), Path(directory)
        compare(exe, root, "ao", "hiz:deferred", ao_view=True)
        compare(exe, root, "mask", "direct:compute", ssr="mask")
        compare(exe, root, "contacts", "direct:forward", contacts="mask")
        compare(exe, root, "bounce", ssgi="bounce")
        compare(exe, root, "volume", volumetrics="scatter", local=True)
        compare(exe, root, "localLights", local_shadows="view")
        compare(exe, root, "scene", ssgi="temporal", motion_blur="cinema", dof="tour")
        profile(exe, root)
