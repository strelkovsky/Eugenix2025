"""Regenerate the sample browser contact sheet using the Vulkan SDK and FFmpeg."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile


def slot(key):
    # Stable across menu reordering. The first five slots belong to gl1..gl5.
    return int(key[2:]) - 1 if key.startswith("gl") else int(key) + 4


def capture(exe, key, folder):
    frame = {"81": 83, "82": 145}.get(key, 18)
    env = dict(os.environ, VK_INSTANCE_LAYERS="VK_LAYER_LUNARG_screenshot",
               VK_SCREENSHOT_FRAMES=str(frame), VK_SCREENSHOT_DIR=str(folder) + os.sep)
    # The vector benchmark itself is an ImGui chart.
    options = [] if key == "82" else ["--no-ui"]
    result = subprocess.run([exe, key, *options, "--frames", str(frame + 4)], env=env,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=120)
    image = folder / f"{frame}.ppm"
    if result.returncode or not image.exists():
        raise RuntimeError(f"Capture failed for {key}\n{result.stdout[-1400:]!r}")
    return image


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("--ffmpeg", default="ffmpeg")
    parser.add_argument("--output", type=Path, default=Path(__file__).with_name("Previews.jpg"))
    args = parser.parse_args()
    entries = subprocess.check_output([args.exe, "--list-all"], text=True).splitlines()
    slots = {slot(row.split()[0]): row.split()[0] for row in entries}
    if len(slots) != len(entries) or min(slots) < 0:
        parser.error("Expected unique positive sample numbers and gl1..gl5")
    rows = max(slots) // 8 + 1
    ffmpeg = [args.ffmpeg, "-nostdin", "-loglevel", "error", "-y"]
    with tempfile.TemporaryDirectory() as temp:
        folder = Path(temp)
        for i in range(8 * rows):
            target = folder / f"tile{i}.ppm"
            if i not in slots:
                target.write_bytes(b"P6\n320 180\n255\n" + bytes(320 * 180 * 3))
                continue
            key = slots[i]
            print(f"Preview {key}", flush=True)
            source = capture(args.exe, key, folder)
            subprocess.run(ffmpeg + ["-i", source, "-vf",
                           "scale=320:180:force_original_aspect_ratio=increase:flags=lanczos,crop=320:180",
                           "-frames:v", "1", "-update", "1", target], check=True)
            source.unlink()
        subprocess.run(ffmpeg + ["-i", folder / "tile%d.ppm", "-vf", f"tile=8x{rows}",
                       "-frames:v", "1", "-q:v", "3", "-update", "1", args.output], check=True)


if __name__ == "__main__":
    main()
