"""Common VulkanSandbox scenarios and child processes for timing and image checks."""
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
DEFAULTS = dict(frames=180, warmup=60, fps=60, in_flight=2, loop=False, env={})


def fingerprint(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def revision():
    def git(*args):
        return subprocess.check_output(["git", "-C", ROOT, *args], stderr=subprocess.DEVNULL,
                                       timeout=10, text=True).strip()
    try:
        return git("rev-parse", "HEAD") + ("+dirty" if git("status", "--porcelain") else "")
    except (OSError, subprocess.SubprocessError):
        return "unknown"


def workloads(path, exe, timeout):
    if path:
        cases = json.loads(path.read_text(encoding="utf-8-sig"))
    else:
        entries = subprocess.check_output([exe, "--list-all"], timeout=timeout)
        keys = [line.split()[0].decode("ascii") for line in entries.splitlines() if line.strip()]
        cases = [dict(name=f"sample-{key}", sample=key) for key in keys]
    if not isinstance(cases, list) or not cases:
        raise ValueError("Suite must be a non-empty array")
    names = set()
    for entry in cases:
        if not isinstance(entry, dict) or set(entry) - DEFAULTS.keys() - {"name", "sample", "camera", "camera_warmup"}:
            raise ValueError(f"Unknown workload fields in {entry}")
        case = {**DEFAULTS, **entry}
        name, sample = case.get("name"), case.get("sample")
        if not isinstance(name, str) or not re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9_-]{0,63}", name) or name.lower() in names:
            raise ValueError(f"Invalid or duplicate workload name {name}")
        names.add(name.lower())
        if not isinstance(sample, str) or not re.fullmatch(r"(gl)?[0-9]+", sample):
            raise ValueError(f"{name} needs a string sample ID")
        case.setdefault("camera_warmup", case["warmup"] if case.get("camera") else 0)
        if (any(type(case[k]) is not int for k in ("frames", "warmup", "fps", "in_flight", "camera_warmup"))
                or min(case["frames"], case["warmup"]) < 1 or case["frames"] + case["warmup"] > 1000000
                or not 1 <= case["fps"] <= 120 or case["in_flight"] not in (1, 2)
                or not 0 <= case["camera_warmup"] <= case["warmup"] or type(case["loop"]) is not bool):
            raise ValueError(f"Invalid timing or frame count for {name}")
        if (not isinstance(case["env"], dict) or
                any(not re.fullmatch("EUGENIX_BISTRO_[A-Z0-9_]+", k) or not isinstance(v, str)
                    for k, v in case["env"].items())):
            raise ValueError(f"Invalid Bistro settings for {name}")
        camera = case.pop("camera", None)
        if camera is not None:
            camera = (path.parent / camera).resolve()
            case["camera_sha256"] = fingerprint(camera)
        elif case["loop"] or case["camera_warmup"]:
            raise ValueError(f"{name} needs a camera path")
        yield case, camera


def sample_environment():
    # Keep unrelated local Bistro experiments out of the selected preset.
    return {k: v for k, v in os.environ.items() if not k.startswith("EUGENIX_BISTRO_")}


def screenshot_options(image, frame, *, visual, ui):
    options = ["--screenshot", image, "--shot-frame", str(frame)]
    if visual:
        options.append("--visual-test")
    if not ui:
        options.append("--no-ui")
    return options


def run_sample(exe, case, camera, options, log, timeout, env):
    command = [exe, case["sample"], *options, "--frames-in-flight", str(case["in_flight"]),
               "--fps", str(case["fps"])]
    if camera:
        if fingerprint(camera) != case["camera_sha256"]:
            raise ValueError(f"Camera file changed during suite: {camera}")
        command.extend(["--camera-play", camera, "--camera-warmup", str(case["camera_warmup"])])
        if case["loop"]:
            command.append("--camera-loop")

    with log.open("xb") as stream:
        result = subprocess.run(command, env={**env, **case["env"]}, timeout=timeout, stdin=subprocess.DEVNULL,
                                stdout=stream, stderr=subprocess.STDOUT)
    if result.returncode:
        raise ValueError(f"Exit {result.returncode}, see {log.name}")
    output = log.read_bytes()
    if any(token in output for token in (b"VUID-", b"SYNC-HAZARD", b"ERROR VALIDATION")):
        raise ValueError(f"Vulkan validation error in {log.name}")
    title = output.partition(b"\n")[0].partition(b" - ")[2].decode("utf-8", errors="replace").strip()
    return title
