"""Compare camera scheduling, memory, barriers and exact output on the same Bistro tour."""
from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from PassDecompositionChecks import compare_plans
from PerformanceTuning import environment


def camera_env(folder, case, aa, tsr, focus, blur, rain, sphere, view, layouts):
    env = environment(case, lighting="pbr", shadows="pcss", ibl="on", aa=aa, tsr=tsr,
                      ssr="off", ssgi="off", ao="temporal", exposure="manual", bloom="lens",
                      dof=focus, motion_blur=blur, weather="rain" if rain else "off",
                      droplets="on" if rain else "off")
    # Hold the allocation strategy constant when comparing grouped and expanded recorders.
    env.update(EUGENIX_BISTRO_IMAGE_POOL="fixed", EUGENIX_BISTRO_GRAPH="unified",
               EUGENIX_BISTRO_LAYOUTS=layouts, EUGENIX_BISTRO_PASSES="expanded",
               EUGENIX_BISTRO_MOTION_TEST="on" if sphere else "off", EUGENIX_BISTRO_MOTION_VIEW="on" if view else "off",
               EUGENIX_BISTRO_BARRIERS="batched", EUGENIX_VK_PIPELINE_CACHE_DIR=str(folder))
    return env


def compare(exe, folder, name, case="direct:forward", *, aa="taa", tsr="off", focus="off", blur="off",
            rain=False, sphere=False, view=False, layouts="auto", frame=83):
    shots = folder / name
    shots.mkdir()
    env = camera_env(folder, case, aa, tsr, focus, blur, rain, sphere, view, layouts)
    delta = 2 * (focus != "off") + 2 * (blur != "off") + int(sphere)
    compare_plans(exe, shots, env, name, frame, delta, "off", "camera", "EUGENIX_BISTRO_CAMERA_PASSES")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro camera passes ") as directory:
        exe, root = Path(sys.argv[1]).resolve(), Path(directory)
        compare(exe, root, "native", "hiz:deferred", focus="tour", blur="cinema", sphere=True, rain=True)
        compare(exe, root, "upscale", "direct:compute", tsr="67", focus="bokeh", blur="long", rain=True)
        compare(exe, root, "fxaa", aa="fxaa", focus="close", blur="short", rain=True)
        compare(exe, root, "depth", aa="fxaa", focus="coc")
        compare(exe, root, "history", tsr="75", frame=210)
        compare(exe, root, "velocity", tsr="85", sphere=True, view=True)
        compare(exe, root, "local", focus="tour", blur="cinema", layouts="local")
        compare(exe, root, "disabled", aa="fxaa")
