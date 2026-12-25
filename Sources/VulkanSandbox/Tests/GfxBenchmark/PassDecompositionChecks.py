"""Verify decomposed screen effects against the grouped frame graph on the same camera tour."""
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


def compare(exe, folder, name, case, ssr, gi, ao, *, frame=83, alias=True, layouts="auto"):
    env = environment(case, lighting="pbr", shadows="pcss", ibl="on", aa="taa", exposure="manual",
                      ssr="off" if ssr == "off" else "on", temporal_ssr="on" if ssr in ("classic", "neural") else "off",
                      ssgi=gi, ao=ao, bloom="lens", dof="off", motion_blur="off")
    env.update(EUGENIX_BISTRO_GRAPH="unified", EUGENIX_BISTRO_LAYOUTS=layouts, EUGENIX_BISTRO_BARRIERS="batched",
               EUGENIX_BISTRO_ALIASING="on" if alias else "off",
               EUGENIX_BISTRO_SSR_DENOISER="scalar" if ssr == "neural" else "classic",
               EUGENIX_BISTRO_STOCHASTIC_SSR="on" if ssr == "neural" else "off",
               EUGENIX_VK_PIPELINE_CACHE_DIR=str(folder))
    shots = folder / name
    shots.mkdir()
    if ssr == "neural":
        # Match the stochastic SSR training check. Hold the camera and projection
        # steady while the GGX sequence and the temporal history advance.
        (shots / "bistro.camera").write_text("BistroCamera 1\n-9 3.6 12 -72 0.9\n")
        env.update(EUGENIX_BISTRO_CAMERA="saved", EUGENIX_BISTRO_CAMERA_DIR=str(shots),
                   EUGENIX_BISTRO_AA="fxaa", EUGENIX_BISTRO_WEATHER="wet")
    delta = 2 * (ssr in ("classic", "neural")) + 2 * (gi != "off") + (ao != "ssao") + (ao == "temporal")
    # Compare complete effect chains, including the otherwise dead AO passes in bounce view.
    env["EUGENIX_BISTRO_PASS_CULLING"] = "off"
    env["EUGENIX_BISTRO_CAMERA_PASSES"] = "grouped"
    return compare_plans(exe, shots, env, name, frame, delta, ssr, "screen", "EUGENIX_BISTRO_PASSES")


def compare_plans(exe, shots, env, name, frame, delta, ssr, label, variable):
    stats = {}
    for mode in ("grouped", "expanded"):
        env[variable] = mode
        options = screenshot_options(shots / (mode + ".png"), frame, visual=True, ui=False)
        log = run(exe, env, "--frames", "12", "--sync", "--lifetimes")
        if "Bistro SSR unavailable" in log and ssr != "off":
            return False
        if ssr == "neural" and ("Bistro SSR denoiser | SCALAR" not in log or "Bistro SSR tracing | stochastic GGX" not in log):
            raise RuntimeError("Missing stochastic SSR or neural filter")
        if f"Bistro {label} passes {mode}" not in log:
            raise RuntimeError(f"Wrong pass mode {mode}")
        plan, = records(log, "Bistro unified plan |")
        sync = counters(log, "GPU sync steady:")
        memory = records(log, "GPU lifetime: frame=8 ")[0]
        if memory["untracked"] or memory["omitted"]:
            raise RuntimeError(f"Incomplete resource tracking {memory}")
        stats[mode] = plan, sync, memory
        run(exe, env, "--frames", str(frame + 3), *options)
        print(name, mode, "nodes", plan["passes"], "edges", plan["edges"], "images", sync["images"],
              "calls", sync["calls2"], "catalog", memory["catalog"], flush=True)

    (old, before, previous), (new, after, current) = stats["grouped"], stats["expanded"]
    if new["passes"] != old["passes"] + delta or (delta and new["edges"] <= old["edges"]):
        raise RuntimeError(f"Missing effect dependencies {old} -> {new}")
    if current["catalog"] != previous["catalog"] or current["nodes"] != previous["nodes"]:
        raise RuntimeError(f"Resource allocation or recorded operations changed {previous} -> {current}")
    if after["review"] > before["review"] or after["images"] > before["images"] or after["calls2"] > before["calls2"]:
        raise RuntimeError(f"Unexpected synchronization {before} -> {after}")
    diff = difference(exe, shots / "grouped.png", shots / "expanded.png", shots / "diff.png", 0, 10)
    print(name, "frame", frame, diff, flush=True)
    if diff["changed"]:
        raise RuntimeError("Decomposing the graph changed pixels")
    return True


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro passes ") as directory:
        exe, root = Path(sys.argv[1]).resolve(), Path(directory)
        cases = [
            compare(exe, root, "history", "hiz:deferred", "classic", "temporal", "temporal"),
            compare(exe, root, "neural", "direct:compute", "neural", "spatial", "temporal"),
            compare(exe, root, "spatial", "direct:forward", "single", "spatial", "gtao", alias=False),
            compare(exe, root, "cut", "direct:deferred", "off", "bounce", "temporal", frame=210),
            compare(exe, root, "local", "direct:forward", "classic", "temporal", "temporal", layouts="local"),
            compare(exe, root, "disabled", "direct:forward", "off", "off", "ssao"),
        ]
        if not any(cases):
            sys.exit(77)
