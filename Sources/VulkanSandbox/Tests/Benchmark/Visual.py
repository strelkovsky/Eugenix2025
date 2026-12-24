"""Record immutable VulkanSandbox reference frames, run visual checks or compare two captures offline."""
import argparse
import datetime
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys

sys.dont_write_bytecode = True
from Workloads import HERE, ROOT, fingerprint, revision, run_sample, sample_environment, screenshot_options, workloads
from VisualReport import write_report
from RegressionCapture import add_capture_options, capture_regressions, validate_capture_options


def read_manifest(folder):
    data = json.loads((folder / "visual.json").read_text(encoding="utf-8"))
    if data["version"] != 1 or not data["images"]:
        raise ValueError(f"Unsupported visual manifest in {folder}")
    for key in data["images"]:
        if not re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9_-]{0,63}-f[0-9]{6}", key):
            raise ValueError(f"Invalid frame name {key}")
    return data


def capture(args, output):
    env = sample_environment()
    sources = {}
    data = dict(version=1, revision=revision(), executable_sha256=fingerprint(args.exe),
                created=datetime.datetime.now(datetime.timezone.utc).isoformat(), images={})
    for case, camera in workloads(None if args.all else args.suite.resolve(), args.exe, args.timeout):
        sample = case["sample"]
        default = case["warmup"] + case["frames"] // 2
        if args.all:
            default = {"81": 83, "82": 145}.get(sample, 18)
        for frame in args.shots or [default]:
            key = f"{case['name']}-f{frame:06}"
            sources[key] = (case, camera)
            print("Capture", key, flush=True)
            image = output / "frames" / (key + ".png")
            log = output / (key + ".log")
            # The matrix preview in sample 82 is itself an ImGui visualization.
            config = dict(case, shot=frame, ui=sample == "82",
                          vector=env.get("EUGENIX_VK_VECTOR", "") if sample == "82" else "")
            options = screenshot_options(image, frame, visual=True, ui=config["ui"])
            item = data["images"][key] = dict(config=config)
            try:
                item["title"] = run_sample(args.exe, case, camera, options, log, args.timeout, env)
                item["sha256"] = fingerprint(image)
                gpu = re.search(rb"\[Info\] GPU: ([^\r\n]+)", log.read_bytes())
                item["gpu"] = gpu[1].decode(errors="replace") if gpu else "unknown"
            except (OSError, ValueError, subprocess.TimeoutExpired) as exc:
                item["error"] = str(exc)
    return data, sources


def verified_image(folder, key, item):
    if "error" in item:
        raise ValueError(item["error"])
    path = folder / "frames" / (key + ".png")
    if fingerprint(path) != item["sha256"]:
        raise ValueError(f"PNG changed since capture: {path}")
    return path


def difference(exe, reference, current, heatmap, tolerance, timeout):
    result = subprocess.run([exe, "--compare-png", reference, current, heatmap, str(tolerance)],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout)
    if result.returncode:
        raise ValueError(result.stdout.decode(errors="replace").strip() or f"Compare exit {result.returncode}")
    fields = next((line.split()[1:] for line in result.stdout.splitlines() if line.startswith(b"Visual ")), [])
    if len(fields) != 10 or not heatmap.is_file():
        raise ValueError("Invalid image comparison result")
    width, height, changed, peak = map(int, fields[:4])
    mae, rmse = map(float, fields[4:6])
    return dict(width=width, height=height, changed=changed, percent=100 * changed / (width * height),
                peak=peak, mae=mae, rmse=rmse, bounds=list(map(int, fields[6:])) if changed else None)


def evaluate(args, data, baseline):
    old = baseline["images"] if baseline else {}
    output = args.out
    rows = []
    for key in dict.fromkeys([*data["images"], *old]):
        item = data["images"].get(key)
        ref = old.get(key)
        row = dict(key=key, title=(item or ref).get("title", ""), status="recorded")
        rows.append(row)
        try:
            if not item:
                raise ValueError("Case missing from current suite")
            current = verified_image(args.current or output, key, item)
            if args.current:
                current = shutil.copyfile(current, output / "frames" / current.name)
            if args.record:
                continue
            if not ref:
                raise ValueError("Missing reference")
            if ref["config"] != item["config"]:
                raise ValueError("Incompatible workload, frame settings or camera path")
            reference = verified_image(args.baseline, key, ref)
            reference = shutil.copyfile(reference, output / "reference" / reference.name)
            heatmap = output / "diff" / current.name
            row.update(difference(args.exe, reference, current, heatmap, args.tolerance, args.timeout))
            failed = row["percent"] > args.max_percent or row["mae"] > args.max_mae
            row["status"] = "regression" if failed else "passed"
        except (ValueError, KeyError, OSError, subprocess.TimeoutExpired) as exc:
            row.update(status="error", error=str(exc))
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--record", action="store_true", help="Create a new baseline folder")
    mode.add_argument("--baseline", type=Path, help="Reference folder containing visual.json")
    source = parser.add_mutually_exclusive_group()
    source.add_argument("--suite", type=Path, default=HERE / "Quick.json")
    source.add_argument("--all", action="store_true", help="Run the full sample catalog")
    source.add_argument("--current", type=Path, help="Existing capture folder for offline comparison")
    parser.add_argument("--out", type=Path, required=True, help="New results folder")
    parser.add_argument("--exe", type=Path, default=ROOT / "Bin/x64/VulkanSandbox.exe")
    parser.add_argument("--shots", type=int, nargs="+", help="Absolute zero-based frame numbers per case")
    parser.add_argument("--timeout", type=int, default=180)
    parser.add_argument("--tolerance", type=int, default=2, help="Ignore pixel deltas up to this RGB level")
    parser.add_argument("--max-percent", type=float, default=.01, help="Allowed percentage above tolerance")
    parser.add_argument("--max-mae", type=float, default=.1, help="Allowed mean absolute RGB error, 0 to 255")
    parser.add_argument("--strict", action="store_true", help="Require identical RGB values")
    add_capture_options(parser)
    args = parser.parse_args()
    validate_capture_options(parser, args)
    if args.current and (args.record or args.shots):
        parser.error("--current requires --baseline and uses the existing shot selection")
    if args.shots and (min(args.shots) < 0 or max(args.shots) >= 1000000 or len(set(args.shots)) != len(args.shots)):
        parser.error("Use unique frame numbers from 0 to 999999")
    if (args.timeout < 1 or not 0 <= args.tolerance <= 255 or
            not 0 <= args.max_percent <= 100 or not 0 <= args.max_mae <= 255):
        parser.error("Invalid timeout or difference thresholds")
    if args.strict:
        args.tolerance = args.max_percent = args.max_mae = 0

    args.exe = args.exe.resolve(strict=True)
    args.out = args.out.resolve()
    baseline = read_manifest(args.baseline) if args.baseline else None
    data = read_manifest(args.current) if args.current else None
    args.out.mkdir(parents=True, exist_ok=False)
    (args.out / "frames").mkdir()
    if baseline:
        (args.out / "reference").mkdir()
        (args.out / "diff").mkdir()
    sources = {}
    if not data:
        data, sources = capture(args, args.out)
    rows = evaluate(args, data, baseline)
    if args.renderdoc_on_regression:
        capture_regressions(args, rows, data, sources, difference)
    write_report(args, data, baseline, rows)
    for row in rows:
        if row["status"] in ("error", "regression"):
            print(row["key"], row["status"], row.get("error", row.get("percent")))
    print(args.out / "report.html")
    if any(row["status"] == "error" for row in rows):
        return 1
    return 3 if any(row["status"] == "regression" for row in rows) else 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ValueError, KeyError, TypeError, OSError, subprocess.SubprocessError) as error:
        sys.exit(f"Visual checks failed: {error}")
