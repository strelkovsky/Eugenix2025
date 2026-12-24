"""Run VulkanSandbox workloads in separate processes and compare versioned reports."""
import argparse
import csv
import datetime
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import re
import subprocess
import sys

sys.dont_write_bytecode = True
from Report import aggregate, compare, read_frames, write_report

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


def measure(exe, folder, case, camera, index, timeout, env):
    stem = f"{case['name']}-{index:02}"
    csv_path = folder / (stem + ".csv")
    command = [exe, case["sample"], "--benchmark-csv", csv_path, "--no-ui",
               "--frames", str(case["warmup"] + case["frames"]), "--warmup", str(case["warmup"]),
               "--frames-in-flight", str(case["in_flight"]), "--fps", str(case["fps"])]
    if camera:
        if fingerprint(camera) != case["camera_sha256"]:
            raise ValueError(f"Camera file changed during suite: {camera}")
        command.extend(["--camera-play", camera, "--camera-warmup", str(case["camera_warmup"])])
        if case["loop"]:
            command.append("--camera-loop")

    log = folder / (stem + ".log")
    with log.open("xb") as stream:
        result = subprocess.run(command, env={**env, **case["env"]}, timeout=timeout, stdin=subprocess.DEVNULL,
                                stdout=stream, stderr=subprocess.STDOUT)
    if result.returncode:
        raise ValueError(f"Exit {result.returncode}, see {log.name}")
    output = log.read_bytes()
    if any(token in output for token in (b"VUID-", b"SYNC-HAZARD", b"ERROR VALIDATION")):
        raise ValueError(f"Vulkan validation error in {log.name}")
    title = output.partition(b"\n")[0].partition(b" - ")[2].decode("utf-8", errors="replace").strip()
    return title, *read_frames(csv_path, case)


def execute(args, folder):
    exe = args.exe.resolve()
    cases = list(workloads(args.suite.resolve() if args.suite else None, exe, args.timeout))
    # Keep unrelated local Bistro experiments out of the selected preset.
    env = {k: v for k, v in os.environ.items() if not k.startswith("EUGENIX_BISTRO_")}
    settings = {k: env.get(k, "") for k in ("VK_INSTANCE_LAYERS", "VK_LAYER_VALIDATE_SYNC",
                                             "EUGENIX_VK_PIPELINE_CACHE")}
    if env.get("EUGENIX_VK_VECTOR"):
        settings["EUGENIX_VK_VECTOR"] = env["EUGENIX_VK_VECTOR"]
    settings.update(cpu=platform.processor(), os=platform.platform(), repeat=args.repeat)
    rev = revision()
    report = dict(version=1, revision=rev, label=args.label or rev, executable_sha256=fingerprint(exe),
                  created=datetime.datetime.now(datetime.timezone.utc).isoformat(), settings=settings, cases={})
    for case, camera in cases:
        item = dict(config=case, runs=[])
        report["cases"][case["name"]] = item
        try:
            for index in range(1, args.repeat + 1):
                print(f"{case['name']}  {index}/{args.repeat}", flush=True)
                title, device, metrics = measure(exe, folder, case, camera, index, args.timeout, env)
                item["title"] = title
                if item.setdefault("device", device) != device:
                    raise ValueError("Device or window changed between repetitions")
                item["runs"].append(metrics)
            item["metrics"] = aggregate(item["runs"])
        except (ValueError, KeyError, csv.Error, OSError, subprocess.TimeoutExpired) as error:
            item["error"] = str(error)
            print(f"FAILED {case['name']}  {error}", file=sys.stderr)
    return report


def load_report(path):
    data = json.loads(path.read_text(encoding="utf-8"))
    if data["version"] != 1 or not data["cases"]:
        raise ValueError(f"Unsupported report {path}")
    return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True, help="New directory for all results")
    parser.add_argument("--exe", type=Path, default=ROOT / "Bin/x64/VulkanSandbox.exe")
    source = parser.add_mutually_exclusive_group()
    source.add_argument("--suite", type=Path, default=HERE / "Quick.json")
    source.add_argument("--all", action="store_true", help="Run every registered sample in its default mode")
    source.add_argument("--current", type=Path, help="Render existing results.json without launching samples")
    parser.add_argument("--repeat", type=int, default=3)
    parser.add_argument("--timeout", type=int, default=180, help="Seconds per process")
    parser.add_argument("--label", help="Display name, defaults to local Git revision")
    parser.add_argument("--baseline", type=Path, help="Earlier results.json")
    parser.add_argument("--percent", type=float, default=5)
    parser.add_argument("--ms", type=float, default=.05)
    parser.add_argument("--fail-on-regression", action="store_true")
    args = parser.parse_args()
    if args.all:
        args.suite = None
    if args.repeat < 1 or args.timeout < 1 or any(not math.isfinite(x) or x < 0 for x in (args.percent, args.ms)):
        parser.error("Invalid repetition count, timeout or threshold")
    if args.fail_on_regression and not args.baseline:
        parser.error("--fail-on-regression requires --baseline")

    baseline = load_report(args.baseline) if args.baseline else None
    folder = args.out.resolve()
    folder.mkdir(parents=True, exist_ok=False)
    report = load_report(args.current) if args.current else execute(args, folder)
    rows = compare(report, baseline, args.percent, args.ms)
    write_report(folder, report, rows, baseline, args.percent, args.ms)
    for row in rows:
        print(f"{row['name']:24} {row['status']:14} {row['detail']}")
    print(folder / "report.html")
    if any(row["status"] in ("failed", "incompatible") for row in rows):
        return 1
    if args.fail_on_regression and any(row["status"] == "regression" for row in rows):
        return 3
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ValueError, KeyError, TypeError, OSError, subprocess.SubprocessError) as exc:
        sys.exit(f"Benchmark error: {exc}")
