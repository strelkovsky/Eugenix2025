"""Compare the same unified frame graph with local and automatic image barriers."""
from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BarrierChecks import run
from PerformanceTuning import environment
from SubresourceChecks import counters
from UnifiedGraphChecks import records
from Visual import difference
from Workloads import screenshot_options


def compare(exe, folder, case, pyramid, shadows, lighting="pbr"):
    submission = case.split(":")[0]
    active = lighting == "pbr"
    env = environment(case, lighting=lighting, shadows=shadows, aa="taa",
                      sky="physical", weather="rain" if active else "off",
                      ssr="on" if active else "off", exposure="manual",
                      bloom="lens" if active else "classic", ssgi="temporal" if active else "off")
    env["EUGENIX_BISTRO_PASSES"] = "grouped"
    env.update(EUGENIX_BISTRO_GRAPH="unified", EUGENIX_BISTRO_BARRIERS="batched",
               EUGENIX_BISTRO_PYRAMID=pyramid, EUGENIX_BISTRO_OCCLUSION="on",
               EUGENIX_BISTRO_TRIANGLES="stats", EUGENIX_VK_PIPELINE_CACHE_DIR=str(folder))
    shots = folder / submission
    shots.mkdir()
    stats = {}
    schedules = []
    for mode in ("local", "auto"):
        env["EUGENIX_BISTRO_LAYOUTS"] = mode
        log = run(exe, env, "--frames", "12", "--sync", "--graph")
        if f"Bistro {submission} unavailable" in log or (
                submission != "direct" and "Bistro GPU indirect unavailable" in log):
            return False
        frame = counters(log, "GPU sync steady:")
        stats[mode] = frame
        plans = records(log, "Bistro image plan |")
        schedule, = records(log, "Bistro unified plan |")
        schedules.append(schedule)
        if f"Bistro image layouts {mode}" not in log or len(plans) != int(mode == "auto"):
            raise RuntimeError(f"Unexpected image plan {plans}")
        if plans:
            plan, = plans
            if not plan["writes"] or not plan["reads"] or plan["mips"] != frame["mipReads"]:
                raise RuntimeError(f"Invalid image plan {plan} vs {frame}")
            if active and not plan["inPlace"]:
                raise RuntimeError("Missing same-layout attachment dependency")
        print(case, mode, plans, "sync", frame, flush=True)
        options = screenshot_options(shots / (mode + ".png"), 83, visual=True, ui=False)
        run(exe, env, "--frames", "86", *options)

    local, auto = stats["local"], stats["auto"]
    if schedules[0] != schedules[1] or any(local[k] != auto[k] for k in ("singleMip", "mipReads", "buffers", "global")):
        raise RuntimeError(f"Frame schedule or unrelated dependencies changed: {stats}")
    if auto["review"] > local["review"] or auto["images"] > local["images"]:
        raise RuntimeError(f"Unexpected image barriers: {stats}")
    diff = difference(exe, shots / "local.png", shots / "auto.png", shots / "diff.png", 0, 10)
    print(case, "frame 83", diff, flush=True)
    if diff["changed"]:
        raise RuntimeError("Image layout tracking changed pixels")
    return True


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro image layouts ") as directory:
        cases = [("hiz:deferred", "mips", "pcss"), ("taskshader:compute", "spd", "checkerboard"),
                 ("temporal:forward", "mips", "pcss"), ("direct:forward", "mips", "pcss", "legacy")]
        if not any([compare(Path(sys.argv[1]).resolve(), Path(directory), *case) for case in cases]):
            sys.exit(77)
