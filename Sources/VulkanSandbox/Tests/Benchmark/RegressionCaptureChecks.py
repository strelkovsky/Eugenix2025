"""Exercise live regression captures with controlled differences in private reference data."""
import csv
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
from types import SimpleNamespace

sys.dont_write_bytecode = True
from RegressionCapture import benchmark_frame, capture_panel, verify_replay
from Visual import difference
from Workloads import HERE, fingerprint

EXE = Path(sys.argv[1]).resolve()
CAPTURE = "--renderdoc-on-regression"


def check(ok, message):
    if not ok:
        raise RuntimeError(message)


def run(script, folder, *options, expected=0, env=None):
    command = [sys.executable, HERE / script, "--exe", EXE, "--out", folder, *options]
    result = subprocess.run(command, env=env, timeout=60)
    check(result.returncode == expected, f"{options} returned {result.returncode} instead of {expected}")


def load(path):
    return json.loads(path.read_text(encoding="utf-8"))


def artifacts(folder, row, expected):
    text = (folder / "report.html").read_text(encoding="utf-8")
    log = (folder / row["capture_log"]).read_text(errors="replace")
    check(not any(token in log for token in ("VUID-", "SYNC-HAZARD", "ERROR VALIDATION")), log)
    if row["capture_status"] == "error" and "RenderDoc API 1.6 unavailable" in log:
        print("RenderDoc is unavailable")
        sys.exit(77)
    check(row["capture_status"] == expected, f"{row} {log}")
    for key in ["capture_path", "capture_image", "capture_log"]:
        check((folder / row[key]).stat().st_size and row[key] in text, f"Missing {key}")
    check(len(list(folder.rglob("*.rdc"))) == 1, "Expected exactly one capture")
    with (folder / "summary.csv").open(encoding="utf-8", newline="") as stream:
        check(next(csv.DictReader(stream))["capture_path"] == row["capture_path"], "Missing CSV link")


def exercise(root):
    manifest = root / "suite.json"
    manifest.write_text(json.dumps([dict(sample="36", name="pbr", camera=str(HERE / "PBR.cam"),
                                         in_flight=1, fps=30, warmup=2, frames=24)]))
    suite = ["--suite", manifest]
    golden = root / "golden"
    shots = [*suite, "--shots", "3", "24"]
    run("Visual.py", root / "invalid", "--record", CAPTURE, expected=2)
    run("Suite.py", root / "offline", "--current", golden, "--baseline", golden, CAPTURE, expected=2)
    run("Visual.py", root / "zero", "--baseline", golden, CAPTURE, "--capture-limit", "0", expected=2)
    run("Visual.py", golden, "--record", *shots)
    options = ["--baseline", golden, *shots, CAPTURE, "--strict"]
    clean = root / "clean"
    run("Visual.py", clean, *options)
    check(not (clean / "captures").exists(), "Passed frames triggered capture")

    # Swap reference frames to simulate a camera error without changing the executable.
    first, last = sorted((golden / "frames").glob("*.png"))
    check(fingerprint(first) != fingerprint(last), "Camera did not move")
    saved = first.read_bytes()
    shutil.copyfile(last, first)
    last.write_bytes(saved)
    meta = load(golden / "visual.json")
    for image in (first, last):
        meta["images"][image.stem]["sha256"] = fingerprint(image)
    (golden / "visual.json").write_text(json.dumps(meta))
    disabled = dict(os.environ, VK_LOADER_LAYERS_DISABLE="VK_LAYER_RENDERDOC_Capture")
    failed = root / "disabled"
    run("Visual.py", failed, *options, expected=3, env=disabled)
    rows = load(failed / "comparison.json")["rows"]
    check(rows[0]["capture_status"] == "error" and rows[1]["capture_status"] == "limit",
          "Missing layer or capture budget mishandled")

    visual = root / "visual"
    run("Visual.py", visual, *options, expected=3)
    rows = load(visual / "comparison.json")["rows"]
    check([row["status"] for row in rows] == ["regression", "regression"], "Primary comparison changed")
    artifacts(visual, rows[0], "matched")
    check(rows[0]["capture_frame"] == 3 and rows[0]["capture_changed"] == 0, "Wrong replay frame")
    check(rows[1]["capture_status"] == "limit", "Extra capture")
    check(fingerprint(first) == meta["images"][first.stem]["sha256"], "Baseline modified")

    # Force a different replay in a separate file. Never label this as a verified reproduction.
    changed = dict(rows[0], capture_image="other.png")
    shutil.copyfile(visual / "frames" / last.name, visual / "other.png")
    item = load(visual / "visual.json")["images"][first.stem]
    verify_replay(SimpleNamespace(out=visual, exe=EXE, timeout=10), changed, item, difference)
    check(changed["capture_status"] == "mismatch" and changed["capture_changed"] > 0 and
          (visual / changed["capture_diff"]).is_file() and changed["capture_diff"] in capture_panel(changed),
          "Replay mismatch not reported")

    # Trigger only the CPU P95 gate regardless of absolute hardware speed.
    measured = root / "measured"
    timing = [*suite, "--repeat", "2"]
    run("Suite.py", measured, *timing)
    baseline = load(measured / "results.json")
    metrics = baseline["cases"]["pbr"]["metrics"]
    metrics.update(cpu_ms=10000, cpu_ms_p95=0)
    if metrics["gpu_ms"] is not None:
        metrics.update(gpu_ms=10000, gpu_ms_p95=10000)
    synthetic = root / "synthetic.json"
    synthetic.write_text(json.dumps(baseline))
    bench = root / "performance"
    run("Suite.py", bench, *timing, "--baseline", synthetic, "--ms", "0", CAPTURE,
        "--fail-on-regression", expected=3)
    row = load(bench / "comparison.json")["rows"][0]
    artifacts(bench, row, "captured")
    check(row["regression_metric"] == "cpu_ms_p95", "Wrong gate")
    with (bench / row["capture_csv"]).open(newline="", encoding="utf-8") as stream:
        frames = list(csv.DictReader(stream))
    p95 = sorted(float(f["cpu_ms"]) for f in frames)[22]
    check(row["capture_ms"] == p95 and float(frames[row["capture_frame"] - 2]["cpu_ms"]) == p95,
          "P95 selection lost the warmup offset")
    check("RenderDoc ready" not in (bench / "pbr-01.log").read_text(errors="replace"),
          "RenderDoc enabled during measurement")

    # Ties and missing GPU timestamps must still select an actual measured CPU frame.
    (root / "cpu-02.csv").write_text("frame,cpu_ms,gpu_ms\n7,2,\n8,3,\n")
    row = dict(name="cpu", regression_metric="cpu_ms", cpu_ms=2.5)
    check(benchmark_frame(root, row, [{"cpu_ms": 8}, {"cpu_ms": 2.5}, {"cpu_ms": 1}]) == 7,
          "Expected first closest frame in second run")


with tempfile.TemporaryDirectory(prefix="Eugenix regression ") as temp:
    exercise(Path(temp))
