"""Cycle the meshlet inspector in preview, then remeasure the lit scene."""

import os
from pathlib import Path
import re
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroWindowTest import run_window


def exercise(exe, folder):
    env = dict(os.environ, EUGENIX_BISTRO_SUBMISSION="taskshader", EUGENIX_BISTRO_MESHLET_VIEW="id",
               EUGENIX_BISTRO_CAMERA="tour", EUGENIX_BISTRO_SHADING="compute", EUGENIX_BISTRO_AA="fxaa",
               EUGENIX_BISTRO_SHADOWS="pcf", EUGENIX_BISTRO_LOD="auto",
               EUGENIX_BISTRO_CONES="off", EUGENIX_BISTRO_HOT_RELOAD="off",
               EUGENIX_BISTRO_TEXTURES="full", EUGENIX_BISTRO_PACKING="full",
               EUGENIX_BISTRO_GEOMETRY_CACHE="on")

    def navigate(data, wait, press):
        if "Bistro GPU indirect unavailable" in data or "Bistro meshlet view requires" in data:
            sys.exit(77)
        wait("Bistro meshlet view id")
        for view in ("lod", "fill", "off"):
            press("M")
            wait("Bistro preview meshlet view " + view)
        press(2)
        wait("Bistro meshlet view off")
        press("Y")
        wait("Bistro AA taa")

    log = run_window(exe, folder, env, navigate)
    if re.findall(r"Bistro meshlet view (\w+)", log) != ["id", "off", "off"]:
        raise RuntimeError(log[-4000:])
    totals = re.findall(r"(\d+) selected \| (\d+) outside \| (\d+) rendered triangles", log)
    if re.findall(r"Bistro AA (\w+)", log) != ["fxaa", "fxaa", "taa"]:
        raise RuntimeError(log[-4000:])
    # Require identical geometry at the same sample positions. Jitter changes depth
    # coverage and Hi-Z rejection, but must not change LOD or frustum selection.
    if len(totals) != 3 or totals[0] != totals[1] or totals[1][:2] != totals[2][:2]:
        raise RuntimeError(f"Geometry changed between diagnostic and lit views: {totals}")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="BistroMeshletView") as temp:
        exercise(sys.argv[1], Path(temp))
