"""Compare Hi-Z or sphere frustum tests with camera LOD and draw order held fixed."""

import os
import re
import subprocess
import sys


def run(submission, shape, frustum="aabb"):
    env = dict(os.environ, EUGENIX_BISTRO_SUBMISSION=submission, EUGENIX_BISTRO_HIZ_BOUNDS=shape,
               EUGENIX_BISTRO_CULLING="primitive", EUGENIX_BISTRO_FRUSTUM_BOUNDS=frustum,
               EUGENIX_BISTRO_FRUSTUM="on", EUGENIX_BISTRO_OCCLUSION="on",
               EUGENIX_BISTRO_LOD="auto", EUGENIX_BISTRO_LOD_BOUNDS="aabb",
               EUGENIX_BISTRO_LOD_PIXEL_BUDGET="1", EUGENIX_BISTRO_PYRAMID="mips",
               EUGENIX_BISTRO_HIZ_MIP="legacy", EUGENIX_BISTRO_GEOMETRY_CACHE="on",
               EUGENIX_BISTRO_TEXTURES="full", EUGENIX_BISTRO_SHADOWS="pcf")
    app = subprocess.run([sys.argv[1], "81", "--frames-in-flight", "2", "--frames", "664"],
                         env=env, timeout=90, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                         text=True, errors="replace")
    log = app.stdout
    if app.returncode or any(s in log for s in ("ERROR VALIDATION", "VUID-", "SYNC-HAZARD", "[Error]")):
        raise RuntimeError(log)
    if "Bistro GPU indirect unavailable" in log or f"Bistro {submission} unavailable" in log:
        print(f"{submission} unavailable")
        sys.exit(77)
    if (f"Bistro Hi-Z bounds | {shape}" not in log or f"Bistro submission {submission} |" not in log or
            f"Bistro frustum bounds | {frustum}" not in log or "Bistro camera LOD bounds | aabb" not in log):
        raise RuntimeError(log)

    if submission == "hiz":
        visible = re.search(r"Bistro culling \| Primitives on \| ([\d.]+) / \d+ visible .*? (\d+) scene triangles", log)
    else:
        visible = re.search(r"Bistro meshlet culling on \| ([\d.]+) / .*? (\d+) rendered triangles", log)
    skipped = re.search(r"(\d+) triangles skipped", log)
    if not visible or not skipped:
        raise RuntimeError(log)
    drawn, hidden = int(visible[2]), int(skipped[1])
    if not drawn or not hidden:
        raise RuntimeError(log)
    print(submission, frustum, shape, visible[1], "in frustum,", drawn, "drawn,", hidden, "skipped", flush=True)
    return visible[1], drawn, hidden


for mode in ("hiz", "meshlets"):
    if "--symmetric" in sys.argv:
        planes = run(mode, "sphere", "sphere")
        paired = run(mode, "sphere", "symmetric")
        if planes != paired:
            raise RuntimeError(f"{mode}: symmetric frustum changed tour visibility: {planes} vs {paired}")
        continue

    box = run(mode, "aabb")
    sphere = run(mode, "sphere")
    hybrid = run(mode, "hybrid")
    # Drawn and skipped counts are independently rounded averages over 600 frames.
    for view in (sphere, hybrid):
        if box[0] != view[0] or abs(sum(box[1:]) - sum(view[1:])) > 1:
            raise RuntimeError(f"{mode}: changing Hi-Z altered the input geometry")
    if len({box[2], sphere[2], hybrid[2]}) != 3:
        raise RuntimeError(f"{mode}: duplicate occlusion results on the Bistro tour")
    # The separate depth prepass is fixed. Temporal visibility can change the next frame's occluders.
    if mode == "hiz" and hybrid[2] < max(box[2], sphere[2]):
        raise RuntimeError("Hybrid bounds lost occlusion against the same depth pyramid")
