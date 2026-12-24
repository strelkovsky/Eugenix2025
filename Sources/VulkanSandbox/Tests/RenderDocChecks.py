"""Check the CLI, then verify the captured frame if the Vulkan layer is installed."""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET


def run(*args, expected=0, optional=False, env=None):
    result = subprocess.run([sys.argv[1], *args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            env=env, timeout=40)
    output = result.stdout.decode(errors="replace")
    print(output, flush=True)
    if optional and result.returncode == 1 and "RenderDoc API 1.6 unavailable" in output:
        sys.exit(77)
    if result.returncode != expected:
        raise RuntimeError(f"Expected exit {expected}, got {result.returncode} for {args}")
    return output


with tempfile.TemporaryDirectory(prefix="Eugenix RenderDoc ") as temp:
    root = Path(temp)
    run("--browser", "--renderdoc-frame", "0", expected=2)
    run("3", "--renderdoc-frame", "-1", expected=2)
    run("3", "--renderdoc-frame", "3", "--frames", "3", expected=2)
    run("3", "--renderdoc", "--visual-test", "--screenshot", root / "test.png", expected=2)
    run("3", "--renderdoc-frame", "1", "--visual-test", "--shot-frame", "2",
        "--screenshot", root / "test.png", expected=2)
    run("3", "--renderdoc", "--benchmark-csv", root / "test.csv", "--frames", "5", "--warmup", "1",
        expected=2)

    args = ["3", "--no-ui", "--renderdoc-frame", "2", "--capture-dir", root]
    disabled = dict(os.environ, VK_LOADER_LAYERS_DISABLE="VK_LAYER_RENDERDOC_Capture")
    if "RenderDoc API 1.6 unavailable" not in run(*args, expected=1, env=disabled):
        raise RuntimeError("Unexpected error with capture layer disabled")

    run(*args, "--frames", "6", optional=True)
    files = list(root.rglob("*.rdc"))
    if len(files) != 1 or not files[0].name.startswith("3-frame-2-") or not files[0].stat().st_size:
        raise RuntimeError(f"Expected exactly one capture for frame 2, got {files}")

    tool = shutil.which("renderdoccmd") or Path(os.environ["ProgramFiles"]) / "RenderDoc/renderdoccmd.exe"
    if Path(tool).is_file():
        xml = root / "frame.xml"
        subprocess.run([tool, "convert", "-f", files[0], "-c", "xml", "-o", xml], check=True, timeout=30)
        frame = ET.parse(xml)
        labels = [node.text for node in frame.findall(".//string[@name='pLabelName']")]
        if labels != ["Uploads", "Sample", "Frame end"]:
            raise RuntimeError(f"Unexpected pass labels: {labels}")
        names = {node.text for node in frame.findall(".//string[@name='ObjectName']")}
        if "Geometry vertices" not in names or not any(name.startswith("Swapchain image") for name in names):
            raise RuntimeError(f"Missing resource names: {names}")
        for command in ["vkCmdDraw", "vkQueuePresentKHR"]:
            if len(frame.findall(f".//chunk[@name='{command}']")) != 1:
                raise RuntimeError(f"Expected exactly one {command}")

    run("3", "--renderdoc-frame", "0", "--capture-dir", root, "--screenshot", root / "test.png")
    if not list(root.rglob("3-frame-0-*.rdc")) or not (root / "test.png").is_file():
        raise RuntimeError("Missing simultaneous first-frame capture and screenshot")
    blocked = root / "file"
    blocked.touch()
    run("3", "--renderdoc-frame", "0", "--capture-dir", blocked, expected=1)
