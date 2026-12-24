"""Integration checks with short real GPU runs and known synthetic baseline changes."""
import copy
import csv
import json
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from Report import aggregate, compare, read_frames


def check(ok, message):
    if not ok:
        raise RuntimeError(message)


def run(*args, expected=0):
    code = subprocess.run(args, timeout=60).returncode
    check(code == expected, f"{args} returned {code}, expected {expected}")


exe = Path(sys.argv[1]).resolve()
here = Path(__file__).resolve().parent
suite = here / "Suite.py"
with tempfile.TemporaryDirectory() as temp:
    root = Path(temp)
    manifest = root / "test.json"
    cases = [{"name": "one", "sample": "2", "in_flight": 1, "warmup": 1, "frames": 1},
             {"name": "two", "sample": "36", "warmup": 2, "frames": 7, "camera": str(here / "PBR.cam")}]
    manifest.write_text(json.dumps(cases))
    out = root / "actual"
    run(sys.executable, suite, "--exe", exe, "--suite", manifest, "--repeat", "2", "--out", out)
    for name in ("summary.csv", "report.html", "results.json"):
        check((out / name).stat().st_size, f"Empty {name}")
    current = json.loads((out / "results.json").read_text(encoding="utf-8"))
    item = current["cases"]["two"]
    check(len(item["runs"]) == 2, "Missing repetitions")
    check(aggregate([{"gpu_ms": n} for n in (1, 200, 2)])["gpu_ms"] == 2, "Expected median")
    path = out / "two-01.csv"
    original = path.read_bytes()
    with path.open(newline="") as stream:
        rows = list(csv.DictReader(stream))
    check([int(r["frame"]) for r in rows] == list(range(2, 9)), "Lost or reordered frames")
    check(all(int(r["triangles"]) > 0 for r in rows), "Missing counters")
    run(exe, "3", "--frames", "2", "--warmup", "1", "--benchmark-csv", path, expected=1)
    check(path.read_bytes() == original, "Existing benchmark overwritten")
    run(exe, "3", "--frames", "2", "--warmup", "2", "--benchmark-csv", root / "bad.csv", expected=2)

    synthetic = root / "synthetic.csv"
    for r in rows:
        r["cpu_ms"] = r["frame"]
        r["gpu_ms"] = ""
    with synthetic.open("w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=rows[0])
        writer.writeheader()
        writer.writerows(rows)
    _, metrics = read_frames(synthetic, item["config"])
    check(metrics["gpu_ms"] is None and metrics["cpu_ms_p50"] == 5 and metrics["cpu_ms_p95"] == 8,
          "Unexpected statistics or fabricated GPU timing")

    baseline = copy.deepcopy(current)
    check(all(r["status"] == "stable" for r in compare(current, baseline, 5, .05)), "Same report changed")
    baseline["cases"]["two"]["config"]["camera_sha256"] = "different"
    check(compare(current, baseline, 5, .05)[1]["status"] == "incompatible", "Different route compared")
    baseline = copy.deepcopy(current)
    item["metrics"]["cpu_ms"] = baseline["cases"]["two"]["metrics"]["cpu_ms"] * 2 + 1
    slower = root / "slower.json"
    slower.write_text(json.dumps(current))
    comparison = root / "comparison"
    run(sys.executable, suite, "--baseline", out / "results.json", "--current", slower,
        "--out", comparison, "--fail-on-regression", expected=3)
    result = json.loads((comparison / "comparison.json").read_text(encoding="utf-8"))
    check(result["rows"][1]["status"] == "regression", "Missed CPU regression")

    # A failed sample must not mask subsequent workloads.
    manifest.write_text(json.dumps([dict(cases[0], sample="9999", name="bad"), cases[0]]))
    run(sys.executable, suite, "--exe", exe, "--suite", manifest, "--repeat", "1", "--out", root / "failed",
        expected=1)
    check((root / "failed/one-01.csv").is_file(), "Suite stopped after the first error")
