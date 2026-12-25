"""Verify graph-planned shadow allocations against the pre-graph pool on the same tour."""
from pathlib import Path
import re
import sys
import tempfile

sys.dont_write_bytecode = True
from AliasingChecks import capture
from BarrierChecks import run
from PerformanceTuning import environment
from Visual import difference
from Workloads import screenshot_options


def verify(log, shared, pinned=False):
    pool = re.findall(r"Bistro graph pool .*images=2 allocations=(\d+) saved=(\d+) pinned=(\d+)", log)
    if len(pool) != 1:
        raise RuntimeError("Expected one cached shadow allocation plan\n" + log[-2000:])
    count, saved, pin = map(int, pool[0])
    rows = re.findall(r"Lifetime (Sun mask|Filtered shadow) nodes=(\d+)\.\.(\d+) .*allocation=(\d+) shared=(\d)",
                      log.split("GPU lifetime: frame=8 ")[-1])
    print("Graph pool", pool, rows, flush=True)
    if count != (1 if shared else 2) or bool(saved) != shared or pin != int(pinned):
        raise RuntimeError("Unexpected graph allocation plan")
    if len(rows) != 2 or {row[0] for row in rows} != {"Sun mask", "Filtered shadow"}:
        raise RuntimeError("Missing mask lifetimes")
    if int(rows[0][2]) >= int(rows[1][1]) or len({row[3] for row in rows}) != count or any(
            int(row[4]) != shared for row in rows):
        raise RuntimeError("Mask lifetimes or physical allocations disagree with the plan")
    return saved


def check(exe, folder, shadows, shading, profile):
    env = environment("performance", lighting="pbr", ao="temporal", shadows=shadows)
    # Keep command capacity identical while comparing only image allocations.
    env.update(EUGENIX_BISTRO_BUFFER_POOL="off", EUGENIX_BISTRO_SHADING=shading, EUGENIX_BISTRO_GRAPH="compiled",
               EUGENIX_BISTRO_SHADOW_PROFILER=profile, EUGENIX_BISTRO_BARRIERS="batched",
               EUGENIX_VK_PIPELINE_CACHE_DIR=str(folder))
    shots = folder / shadows
    shots.mkdir()
    catalog = {}
    for mode in ("legacy", "on"):
        env["EUGENIX_BISTRO_ALIASING"] = mode
        _, _, catalog[mode], log = capture(exe, env, "--sync")
        if "Bistro ray queries unavailable" in log or "Bistro compute lighting unavailable" in log:
            return False
        saved = verify(log, mode == "on")
        options = screenshot_options(shots / (mode + ".png"), 83, visual=True, ui=False)
        run(exe, env, "--frames", "86", *options)

    if catalog["legacy"] - catalog["on"] != saved:
        raise RuntimeError(f"Allocation delta differs from {saved}: {catalog}")
    diff = difference(exe, shots / "legacy.png", shots / "on.png", shots / "diff.png", 0, 10)
    print(shadows, "catalog", catalog, "saved", saved, "frame 83", diff, flush=True)
    if diff["changed"]:
        raise RuntimeError("Transient allocation changed the rendered image")

    if shadows == "checkerboard":
        _, _, _, log = capture(exe, env, "--inspect", "Sun mask")
        verify(log, False, pinned=True)
        if "GPU inspector: Sun mask" not in log:
            raise RuntimeError("Failed to inspect original shadow rays")
        env["EUGENIX_BISTRO_ALIASING"] = "off"
        kind, _, _, log = capture(exe, env)
        verify(log, False)
        if kind != "separate":
            raise RuntimeError("Expected both pools disabled")
    return True


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro transient ") as directory:
        cases = (("deferred", "soft", "off"), ("compute16", "checkerboard", "on"))
        if not any([check(Path(sys.argv[1]).resolve(), Path(directory), shadows, shading, profile)
                    for shading, shadows, profile in cases]):
            sys.exit(77)
