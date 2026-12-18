"""Capture and read PPM frames with the Vulkan SDK screenshot layer."""

import os
import subprocess


def capture_frames(exe, folder, env, frames, limit):
    folder.mkdir(exist_ok=True)
    env.update(VK_INSTANCE_LAYERS="VK_LAYER_KHRONOS_validation;VK_LAYER_LUNARG_screenshot",
               VK_SCREENSHOT_FRAMES=",".join(map(str, frames)), VK_SCREENSHOT_DIR=str(folder) + os.sep)
    subprocess.run([exe, "81", "--frames-in-flight", "2", "--frames", str(limit)], env=env, check=True)


def pixels(folder, frame):
    header = (folder / f"{frame}.ppm").read_bytes().split(b"\n", 4)
    if header[0] != b"P6" or header[3] != b"255":
        raise RuntimeError(f"Unexpected screenshot format at frame {frame}")
    width, height = map(int, header[1:3])
    return width, height, header[4]
