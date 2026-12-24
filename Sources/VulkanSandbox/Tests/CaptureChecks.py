"""Verify capture through the real swapchain and Windows codecs without an SDK screenshot layer."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def run(*args, expected=0):
    result = subprocess.run([sys.argv[1], *args], timeout=35)
    if result.returncode != expected:
        raise RuntimeError(f"{args} returned {result.returncode}, expected {expected}")


def check_png(path):
    data = path.read_bytes()
    if not data.startswith(b"\x89PNG\r\n\x1a\n") or data[-8:-4] != b"IEND":
        raise RuntimeError("Incomplete PNG")
    size = struct.unpack_from(">II", data, 16)
    if not all(size):
        raise RuntimeError("Empty PNG")
    return size


def check_movie(path, size, frames):
    data = path.read_bytes()
    if data[4:8] != b"ftyp" or b"mdat" not in data:
        raise RuntimeError("Missing MP4 header or payload")
    moov = data.index(b"moov")
    entry = data.index(b"avc1", moov)
    dimensions = struct.unpack_from(">HH", data, entry + 28)
    count = struct.unpack_from(">I", data, data.index(b"stsz", moov) + 12)[0]
    if dimensions != tuple(n + n % 2 for n in size) or count != frames:
        raise RuntimeError(f"Unexpected H.264 stream {dimensions} with {count} samples")


with tempfile.TemporaryDirectory() as temp:
    root = Path(temp) / "recording test"
    image = root / "last.png"
    movie = root / "video.mp4"
    run("2", "--no-ui", "--frames-in-flight", "1", "--screenshot", image, "--shot-frame", "2")
    check_png(image)
    original = image.read_bytes()
    run("3", "--screenshot", image, expected=1)
    if image.read_bytes() != original:
        raise RuntimeError("Existing image overwritten")
    run("3", "--video", movie, "--frames", "2", "--start-frame", "2", expected=2)
    if movie.exists():
        raise RuntimeError("Invalid range created output")
    last = root / "final.png"
    run("3", "--frames", "9", "--start-frame", "2", "--fps", "30",
        "--video", movie, "--shot-frame", "8", "--screenshot", last)
    check_movie(movie, check_png(last), 7)
    original = movie.read_bytes()
    run("3", "--video", movie, "--frames", "1", expected=1)
    if movie.read_bytes() != original:
        raise RuntimeError("Existing video overwritten")
