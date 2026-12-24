"""Optional RenderDoc reruns after the last measurement. Only use workloads from the live run."""
import csv
from html import escape
import subprocess

from Workloads import fingerprint, run_sample, sample_environment, screenshot_options


def add_capture_options(parser):
    parser.add_argument("--renderdoc-on-regression", action="store_true",
                        help="After comparison, rerun regressed frames with RenderDoc")
    parser.add_argument("--capture-limit", type=int, help="Maximum number of reruns per report (default 1)")


def validate_capture_options(parser, args):
    if args.renderdoc_on_regression and (not args.baseline or args.current):
        parser.error("--renderdoc-on-regression requires a live comparison with --baseline")
    if args.capture_limit is not None and (not args.renderdoc_on_regression or args.capture_limit < 1):
        parser.error("--capture-limit requires --renderdoc-on-regression and a positive count")
    if args.capture_limit is None:
        args.capture_limit = 1


def benchmark_frame(folder, row, runs):
    # The median can lie between two runs. First select the closest measured run,
    # then a real frame closest to that run's statistic, using the absolute CSV index.
    metric = row["regression_metric"]
    index, run = min(enumerate(runs, 1), key=lambda pair: abs(pair[1][metric] - row[metric]))
    target = run[metric]
    column = metric.removesuffix("_p95")
    csv_path = folder / f"{row['name']}-{index:02}.csv"
    with csv_path.open(encoding="utf-8", newline="") as stream:
        samples = ((float(line[column]), int(line["frame"])) for line in csv.DictReader(stream))
        value, frame = min(samples, key=lambda pair: abs(pair[0] - target))
    row.update(capture_run=index, capture_ms=value, capture_csv=csv_path.name)
    return frame


def replay(args, row, data, case, camera, compare_images):
    visual = compare_images is not None
    key = row["key"] if visual else row["name"]
    if visual:
        item = data["images"][key]
        frame = item["config"]["shot"]
    else:
        frame = benchmark_frame(args.out, row, data["cases"][key]["runs"])
    row["capture_frame"] = frame
    print(f"RenderDoc | {key} | frame {frame}", flush=True)

    if fingerprint(args.exe) != data["executable_sha256"]:
        raise ValueError("Executable changed after the original run")
    folder = args.out / "captures" / ("case-" + key)
    folder.mkdir(parents=True, exist_ok=False)
    log = folder / "replay.log"
    image = folder / "replay.png"
    options = screenshot_options(image, frame, visual=visual, ui=item["config"]["ui"] if visual else False)
    options.extend(["--renderdoc-frame", str(frame), "--capture-dir", folder])

    def relative(path):
        return path.relative_to(args.out).as_posix()

    try:
        run_sample(args.exe, case, camera, options, log, args.timeout, sample_environment())
    finally:
        if log.is_file():
            row["capture_log"] = relative(log)

    files = list((folder / "RenderDoc").glob(f"{case['sample']}-frame-{frame}-*.rdc"))
    if len(files) != 1 or not files[0].stat().st_size:
        raise ValueError("Expected one non-empty RenderDoc file for the selected frame")
    row.update(capture_path=relative(files[0]), capture_bytes=files[0].stat().st_size)
    if not image.is_file():
        raise ValueError("Missing replay screenshot")
    row["capture_image"] = relative(image)
    if visual:
        verify_replay(args, row, item, compare_images)
    else:
        row["capture_status"] = "captured"


def verify_replay(args, row, item, compare_images):
    original = args.out / "frames" / (row["key"] + ".png")
    if fingerprint(original) != item["sha256"]:
        raise ValueError("Original PNG changed before replay verification")
    image = args.out / row["capture_image"]
    diff = image.with_name("replay-diff.png")
    result = compare_images(args.exe, original, image, diff, 0, args.timeout)
    row.update(capture_changed=result["changed"], capture_peak=result["peak"])
    if result["changed"]:
        row.update(capture_status="mismatch", capture_diff=diff.relative_to(args.out).as_posix())
    else:
        diff.unlink()
        row["capture_status"] = "matched"


def capture_regressions(args, rows, data, sources, compare_images=None):
    regressions = (row for row in rows if row["status"] == "regression")
    for number, row in enumerate(regressions, 1):
        if number > args.capture_limit:
            row["capture_status"] = "limit"
            continue
        key = row["key"] if compare_images else row["name"]
        try:
            case, camera = sources[key]
            replay(args, row, data, case, camera, compare_images)
        except (OSError, ValueError, KeyError, csv.Error, subprocess.SubprocessError) as error:
            row.update(capture_status="error", capture_error=str(error))
        print(f"{key} RenderDoc {row['capture_status']} {row.get('capture_error', row.get('capture_path', ''))}",
              flush=True)


def capture_panel(row):
    status = row.get("capture_status")
    if not status:
        return ""
    if status == "limit":
        return "<p>RenderDoc · Capture limit reached</p>"
    title = f"RenderDoc · Frame {row['capture_frame']}" if "capture_frame" in row else "RenderDoc"
    if "capture_run" in row:
        title += f" · {row['regression_metric']} · Run {row['capture_run']} · {row['capture_ms']:.4f} ms"
    if status == "error":
        message = escape(row["capture_error"])
    elif status == "matched":
        message = "Exact RGB match with the failing frame"
    elif status == "mismatch":
        message = f"Replay differs from the failing frame · {row['capture_changed']:,} pixels · Peak {row['capture_peak']}"
    else:
        message = "Representative frame from the original timing CSV. Replay timings are excluded."
    links = []
    for field, label in (("path", "Capture .rdc"), ("image", "Replay PNG"), ("diff", "Replay difference"),
                         ("csv", "Measured frames"), ("log", "Replay log")):
        path = row.get("capture_" + field)
        if path:
            if field == "path":
                label += f" ({row['capture_bytes'] / 1048576:.2f} MiB)"
            links.append(f'<a href="{escape(path)}">{label} ↗</a>')
    color = "#ffda9d" if status in ("error", "mismatch") else "#6edfc7"
    return (f'<aside style="margin:18px 0 8px;padding:12px 16px;background:#0b1220;border-left:3px solid {color}">'
            f'<b>{title}</b><p style="color:{color}">{message}</p>{" &nbsp; · &nbsp; ".join(links)}</aside>')
