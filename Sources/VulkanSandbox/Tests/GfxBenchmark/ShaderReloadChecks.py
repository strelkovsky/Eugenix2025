"""Exercise hot reload in one running Bistro instance, using a private copy of the GLSL."""

from pathlib import Path
import os
import re
import shutil
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroWindowTest import run_window


def reload_groups(source, data, wait, press):
    if any(token in data for token in ("Bistro taskshader unavailable", "Bistro task group size 64 unavailable",
                                        "Bistro GPU indirect unavailable", "Bistro mesh queries unavailable")):
        sys.exit(77)
    task = source / "Bistro.task"
    original = task.read_text()
    task.write_text(original.replace("local_size_x_id = 0", "local_size_x_id = 7"))
    press(5)
    wait("shader interface changed")

    # A new instruction can renumber SPIR-V IDs without changing the specialization contract.
    # The mask and atomic variants use backFacing, the direct variant does not.
    task.write_text(original.replace("1e-5", "1e-5 * max(1.0, abs(delta.x))"))
    press(5)
    wait("applied 2 stages | 1 pipeline")
    wait(" | 600 frames ", 2)
    task.write_text(original)
    press(5)
    wait("applied 2 stages | 1 pipeline", 2)
    wait(" | 600 frames ", 3)


def exercise(exe, folder, groups):
    source = folder / "GLSL copy"
    shutil.copytree(Path(__file__).resolve().parents[2] / "Shaders/GfxBenchmark", source)
    aa = source / "BistroAA.frag"
    history = source / "BistroShadowHistory.glsl"
    ray = source / "BistroRay.comp"
    original = aa.read_text()
    env = dict(os.environ, EUGENIX_BISTRO_HOT_RELOAD="off", EUGENIX_BISTRO_SHADER_DIR=str(source),
               EUGENIX_BISTRO_SHADOWS="checkerboard", EUGENIX_BISTRO_SHADING="compute",
               EUGENIX_BISTRO_LIGHTING="pbr", EUGENIX_BISTRO_IBL="on", EUGENIX_BISTRO_PROBES="corrected",
               EUGENIX_BISTRO_TEXTURES="full", EUGENIX_BISTRO_GEOMETRY_CACHE="on", EUGENIX_BISTRO_BLOOM="lens",
               EUGENIX_BISTRO_GRADE="cinema", EUGENIX_BISTRO_DOF="tour",
               EUGENIX_BISTRO_MOTION_BLUR="cinema", EUGENIX_BISTRO_SSGI="temporal")
    if groups:
        env.update(EUGENIX_BISTRO_SUBMISSION="taskshader", EUGENIX_BISTRO_MESH_GROUP_SIZE="32",
                   EUGENIX_BISTRO_TASK_GROUP_SIZE="64", EUGENIX_BISTRO_TASK_COMPACTION="mask",
                   EUGENIX_BISTRO_CONES="single", EUGENIX_BISTRO_MESH_QUERIES="on",
                   EUGENIX_BISTRO_TASK_PAYLOAD="packed",
                   EUGENIX_BISTRO_SHADOWS="pcf", EUGENIX_BISTRO_TRIANGLES="stats")

    def reload(data, wait, press):
        if groups:
            reload_groups(source, data, wait, press)
        else:
            if "Bistro ray queries unavailable" in data:
                sys.exit(77)
            press(5)
            wait("applied 0 stages | 0 pipelines")
            # Changing the integration shaders must rebuild the cached tables and street probes.
            lut = source / "BistroBRDF.comp"
            lut.write_text(lut.read_text().replace("1024u", "512u"))
            probe = source / "BistroIBL.comp"
            probe.write_text(probe.read_text().replace(".5 * log2", ".52 * log2"))
            sky = source / "BistroSkyView.frag"
            sky.write_text(sky.read_text().replace("const float g = .76", "const float g = .75"))
            lens = source / "BistroLens.frag"
            lens.write_text(lens.read_text().replace("t * .055", "t * .050"))
            focus = source / "BistroFocus.glsl"
            focus.write_text(focus.read_text().replace("lens.y * (lens.x", ".98 * lens.y * (lens.x"))
            blur = source / "BistroMotionBlur.frag"
            blur.write_text(blur.read_text().replace("depth * .025", "depth * .027"))
            gi = source / "BistroSSGI.frag"
            gi.write_text(gi.read_text().replace("min(320.0,", "min(319.0,"))
            grade = source / "BistroGrade.comp"
            grade.write_text(grade.read_text().replace("smoothstep(.18, .82", "smoothstep(.17, .82"))
            press(5)
            # The shared sources also produce six SceneRenderer DoF/motion variants,
            # glTF SSGI and local IBL. Only the nine Bistro pipelines are live.
            wait("applied 17 stages | 9 pipelines")
            wait("Bistro grade cinema | LUT builds 2")
            wait("Bistro sky physical | LUT builds 2")
            wait("Bistro IBL on | convolutions 2 | LUT builds 2")
            wait("Bistro probes corrected | local captures 4")
            # A good fragment edit must not leak through a bad compute shader.
            aa.write_text(original.replace(".045", ".047"))
            good = ray.read_text()
            ray.write_text(good + "\n#error broken_batch\n")
            press(5)
            wait("broken_batch")
            ray.write_text(good)
            aa.write_text(original.replace("binding = 5", "binding = 6"))
            press(5)
            wait("shader interface changed")
            aa.write_text(original.replace(".045", ".047"))
            history.write_text(history.read_text().replace("62.0", "61.0"))
            shadow = source / "BistroShadow.frag"
            shadow.write_text(shadow.read_text().replace(".38", ".39"))
            press(5)
            # Editing the AA source updates both variants. Only the graded pipeline is live.
            wait("applied 5 stages | 4 pipelines")
            wait("Bistro IBL on | convolutions 3 | LUT builds 2")
            wait("Bistro probes corrected | local captures 6")
            press(6)
            wait("applied 0 stages | 0 pipelines", 2)
            ray.write_text(good.replace(".38", ".36"))
            wait("applied 4 stages | 1 pipeline")
            wait(" | 600 frames ", 4)

    data = run_window(exe, folder, env, reload)
    # Only successfully swapped pipelines belong to the reload snapshot.
    graphics = re.findall(r"Pipeline reload graphics \| (\d+) creates", data)
    compute = re.findall(r"Pipeline reload compute \| (\d+) creates", data)
    totals = [int(g) + int(c) for g, c in zip(graphics, compute)]
    print("\n".join(line for line in data.splitlines() if line.startswith("Pipeline reload")))
    if len(graphics) != len(compute) or totals != ([1, 1] if groups else [9, 4, 1]):
        raise RuntimeError(f"Unexpected pipeline creation counts on reload: {totals}")
    if groups and ("Bistro task shader | 64 lanes" not in data or
                   "Bistro mesh shader | VK_EXT_mesh_shader | 32 lanes" not in data or
                   data.count("Bistro task payload packed | 256 bytes/group | 64 lanes") != 3 or
                   data.count("Bistro submission taskshader") != 3 or
                   data.count("| 0 frames differ from visibility") != 3):
        raise RuntimeError(data[-4000:])
    if (data.count("previous shaders kept") != (1 if groups else 2) or
            data.count("Bistro geometry cache") != 1 or data.count(" | 600 frames ") != (3 if groups else 4)):
        raise RuntimeError(data[-4000:])


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Bistro reload ") as directory:
        exercise(sys.argv[1], Path(directory), "--groups" in sys.argv)
