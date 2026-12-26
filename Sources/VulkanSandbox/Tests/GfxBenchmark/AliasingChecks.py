"""Check actual pooled memory, alias handoffs, and pixel identity on the same Bistro tour."""
from pathlib import Path
import re
import sys
import tempfile

sys.dont_write_bytecode = True
from BarrierChecks import run
from PerformanceTuning import environment
from Visual import difference
from Workloads import screenshot_options


def capture(exe, env, *options):
    log = run(exe, env, "--frames", "12", "--lifetimes", *options)
    row = next((s for s in log.splitlines() if s.startswith("GPU lifetime: frame=8 ")), "")
    stats = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", row)}
    slot = re.search(r"Bistro transient images (shared|separate) \| (\d+x\d+) \| saved=(\d+)", log)
    if not slot or not stats or stats["omitted"] or stats["untracked"]:
        raise RuntimeError(log[-3000:])
    print(slot[0], row, flush=True)
    return slot[1], int(slot[3]), stats["catalog"], log


def check(exe, folder):
    env = environment("performance", lighting="pbr", ao="temporal", shadows="pcss")
    # Keep command capacity identical while comparing only image allocations.
    # Exercise the original fixed pair. Automatic plans have a separate allocation-delta test.
    env.update(EUGENIX_BISTRO_IMAGE_POOL="fixed", EUGENIX_BISTRO_BUFFER_POOL="off",
               EUGENIX_BISTRO_SHADING="deferred", EUGENIX_BISTRO_BARRIERS="batched",
               EUGENIX_VK_PIPELINE_CACHE_DIR=str(folder), EUGENIX_BISTRO_ALIASING="off")
    kind, saved, baseline, _ = capture(exe, env)
    if kind != "separate" or saved:
        raise RuntimeError("Aliasing disabled but images still shared")
    env["EUGENIX_BISTRO_ALIASING"] = "on"
    kind, saved, pooled, log = capture(exe, env)
    if kind != "shared" or not saved or baseline - pooled != saved:
        raise RuntimeError(f"Unexpected allocation delta {baseline - pooled} vs {saved}")
    shared = re.findall(r"Lifetime (GTAO raw|Atmosphere) nodes=\d+\.\.\d+ slot=0 .*allocation=(\d+) shared=1", log)
    if {name for name, _ in shared} != {"GTAO raw", "Atmosphere"} or len({key for _, key in shared}) != 1:
        raise RuntimeError(f"Expected one shared allocation and no new candidate for it: {shared}")

    # Spatial SSGI also uses the atmosphere target before raw GTAO.
    for gi in ("temporal", "spatial"):
        env["EUGENIX_BISTRO_SSGI"] = gi
        shots = folder / gi
        shots.mkdir()
        for mode in ("off", "on"):
            env["EUGENIX_BISTRO_ALIASING"] = mode
            options = screenshot_options(shots / (mode + ".png"), 83, visual=True, ui=False)
            log = run(exe, env, "--frames", "86", *options)
            if ("Bistro transient images shared" in log) != (mode == "on"):
                raise RuntimeError(log[-2600:])
        diff = difference(exe, shots / "off.png", shots / "on.png", shots / "diff.png", 0, 10)
        print("Bistro aliasing frame 83", gi, diff, flush=True)
        if diff["changed"]:
            raise RuntimeError("Aliasing changed the rendered image")

    env["EUGENIX_BISTRO_AO"] = "gtao"
    kind, saved, _, _ = capture(exe, env)
    if kind != "separate" or saved:
        raise RuntimeError("Spatial GTAO needs simultaneous input and output")
    env["EUGENIX_BISTRO_AO"] = "temporal"
    kind, saved, _, log = capture(exe, env, "--inspect", "GTAO raw")
    if kind != "separate" or saved or "GPU inspector: GTAO raw" not in log:
        raise RuntimeError("Raw preview was not preserved\n" + log[-2000:])


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro aliasing ") as directory:
        check(Path(sys.argv[1]).resolve(), Path(directory))
