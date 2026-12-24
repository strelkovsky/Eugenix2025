"""Run VulkanSandbox workloads in separate processes and compare versioned reports."""
import argparse
import csv
import datetime
import json
import math
from pathlib import Path
import platform
import subprocess
import sys

sys.dont_write_bytecode = True
from Report import aggregate, compare, read_frames, write_report
from RegressionCapture import add_capture_options, capture_regressions, validate_capture_options
from Workloads import HERE, ROOT, fingerprint, revision, run_sample, sample_environment, workloads


def measure(exe, folder, case, camera, index, timeout, env):
    stem = f"{case['name']}-{index:02}"
    csv_path = folder / (stem + ".csv")
    options = ["--benchmark-csv", csv_path, "--no-ui", "--frames", str(case["warmup"] + case["frames"]),
               "--warmup", str(case["warmup"])]
    title = run_sample(exe, case, camera, options, folder / (stem + ".log"), timeout, env)
    return title, *read_frames(csv_path, case)


def execute(args, folder):
    exe = args.exe.resolve()
    cases = list(workloads(args.suite.resolve() if args.suite else None, exe, args.timeout))
    env = sample_environment()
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
    return report, {case["name"]: (case, camera) for case, camera in cases}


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
    add_capture_options(parser)
    args = parser.parse_args()
    validate_capture_options(parser, args)
    if args.all:
        args.suite = None
    if args.repeat < 1 or args.timeout < 1 or any(not math.isfinite(x) or x < 0 for x in (args.percent, args.ms)):
        parser.error("Invalid repetition count, timeout or threshold")
    if args.fail_on_regression and not args.baseline:
        parser.error("--fail-on-regression requires --baseline")

    baseline = load_report(args.baseline) if args.baseline else None
    args.out = args.out.resolve()
    args.out.mkdir(parents=True, exist_ok=False)
    sources = {}
    if args.current:
        report = load_report(args.current)
    else:
        report, sources = execute(args, args.out)
    rows = compare(report, baseline, args.percent, args.ms)
    if args.renderdoc_on_regression:
        capture_regressions(args, rows, report, sources)
    write_report(args.out, report, rows, baseline, args.percent, args.ms)
    for row in rows:
        print(f"{row['name']:24} {row['status']:14} {row['detail']}")
    print(args.out / "report.html")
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
