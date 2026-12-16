"""Compare CPU and GPU camera LOD on the fixed first view, before temporal occlusion."""

import os
import re
import subprocess
import sys


mode = sys.argv[2] if len(sys.argv) > 2 else "aabb"
bounds = "sphere" if mode == "sphere" else "aabb"


def run(submission, budget, lod="auto", shape=bounds, frustum="aabb", culling="primitive"):
    env = dict(os.environ, EUGENIX_BISTRO_SUBMISSION=submission, EUGENIX_BISTRO_LOD=lod,
               EUGENIX_BISTRO_LOD_BOUNDS=shape, EUGENIX_BISTRO_FRUSTUM_BOUNDS=frustum,
               EUGENIX_BISTRO_LOD_GENERATION="independent", EUGENIX_BISTRO_LOD_WEIGHTS="default",
               EUGENIX_BISTRO_LOD_ERROR_MODE="standard", EUGENIX_BISTRO_RT_LOD="off",
               EUGENIX_BISTRO_MESHOPT="full", EUGENIX_BISTRO_INDEX_FILTER="off",
               EUGENIX_BISTRO_VERTEX_REMAP="off", EUGENIX_BISTRO_CULLING=culling,
               EUGENIX_BISTRO_PACKING="full", EUGENIX_BISTRO_GEOMETRY_CACHE="on",
               EUGENIX_BISTRO_TEXTURES="full", EUGENIX_BISTRO_SHADOWS="pcf")
    if budget is None:
        env.pop("EUGENIX_BISTRO_LOD_PIXEL_BUDGET", None)
    else:
        env["EUGENIX_BISTRO_LOD_PIXEL_BUDGET"] = str(budget)

    app = subprocess.run([sys.argv[1], "81", "--frames-in-flight", "1", "--frames", "4"],
                         env=env, timeout=90, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                         text=True, errors="replace")
    log = app.stdout
    if app.returncode or any(s in log for s in ("ERROR VALIDATION", "VUID-", "SYNC-HAZARD", "[Error]")):
        raise RuntimeError(log)
    if submission == "mdi" and "Bistro GPU indirect unavailable" in log:
        print("GPU indirect unavailable")
        sys.exit(77)

    match = re.search(r"Bistro initial LOD \| (\w+) \| ([\d.]+) px \| "
                      r"(\d+) / (\d+) / (\d+) primitives \| (\d+) triangles", log)
    expected = 0 if lod == "off" else (1 if budget is None else budget)
    # The direct CPU queue keeps the six-plane sphere test.
    active = "sphere" if submission == "direct" and frustum == "symmetric" else frustum
    if (f"Bistro frustum bounds | {active}" not in log or
            f"Bistro camera LOD bounds | {shape}" not in log or
            not match or match[1] != submission or float(match[2]) != expected):
        raise RuntimeError(log)
    print(culling, frustum, shape, match[0], flush=True)
    return tuple(map(int, match.groups()[2:]))


if mode == "frustum":
    for culling in ("primitive", "material"):
        def compare(frustum, shape):
            cpu = run("direct", 1, shape=shape, frustum=frustum, culling=culling)
            gpu = run("mdi", 1, shape=shape, frustum=frustum, culling=culling)
            if not cpu[3] or cpu != gpu:
                raise RuntimeError(f"{culling} {frustum} CPU/GPU mismatch: {cpu} vs {gpu}")
            return cpu

        box = compare("aabb", "aabb")
        sphere = compare("sphere", "aabb")
        both = compare("sphere", "sphere")
        if compare("symmetric", "aabb") != sphere or compare("symmetric", "sphere") != both:
            raise RuntimeError(f"{culling}: symmetric frustum changed the initial visible geometry")
        if culling == "primitive" and sum(box[:3]) == sum(sphere[:3]):
            raise RuntimeError("Frustum shape did not affect primitive visibility")
        if sum(sphere[:3]) != sum(both[:3]) or sphere[3] == both[3]:
            raise RuntimeError("LOD distance and frustum shape are not independent")
    sys.exit(0)


for submission in ("direct", "mdi"):
    views = [run(submission, 4, "off"), run(submission, .5),
             run(submission, None), run(submission, 4)]
    if not views[0][0] or views[0][1:3] != (0, 0):
        raise RuntimeError("Disabling camera LOD did not force LOD0")
    for before, after in zip(views, views[1:]):
        if (sum(before[:3]) != sum(after[:3]) or after[0] > before[0] or
                after[2] < before[2] or after[3] >= before[3]):
            raise RuntimeError(f"Unexpected LOD transition from {before} to {after}")
    if submission == "direct":
        reference = views
        if bounds == "sphere":
            if run("direct", 4, "off", "aabb") != views[0]:
                raise RuntimeError("The LOD distance changed LOD0 visibility")
            box = run("direct", 1, shape="aabb")
            if sum(box[:3]) != sum(views[2][:3]) or box[3] == views[2][3]:
                raise RuntimeError("Sphere mode changed frustum visibility or did not affect LOD")
    elif views != reference:
        raise RuntimeError(f"CPU and GPU LOD counts differ: {reference} vs {views}")
