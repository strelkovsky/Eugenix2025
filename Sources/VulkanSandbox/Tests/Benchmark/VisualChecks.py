"""Short live captures and controlled negative cases, all in a private temporary directory."""
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from Workloads import fingerprint

EXE = Path(sys.argv[1]).resolve()
HERE = Path(__file__).resolve().parent


def check(ok, message):
    if not ok:
        raise RuntimeError(message)


def run(folder, *options, expected=0):
    command = [sys.executable, HERE / "Visual.py", "--exe", EXE, "--out", folder, *options]
    result = subprocess.run(command, timeout=60)
    check(result.returncode == expected, f"Expected exit {expected}, got {result.returncode} for {options}")
    return json.loads((folder / "comparison.json").read_text(encoding="utf-8"))


with tempfile.TemporaryDirectory() as temp:
    root = Path(temp)
    manifest = root / "checks.json"
    manifest.write_text(json.dumps([{"sample": "5", "name": "texture"},
                                    {"sample": "36", "name": "ibl", "camera": str(HERE / "PBR.cam"),
                                     "camera_warmup": 0}]))
    golden, live = root / "golden", root / "live"
    cases = ["--suite", manifest, "--shots", "2", "19"]
    run(golden, "--record", *cases)
    baseline = ["--baseline", golden]
    report = run(live, *baseline, *cases, "--strict")
    check(report["counts"] == {"passed": 4}, "Non-repeatable capture")
    check(all(row["peak"] == 0 and row["mae"] == 0 for row in report["rows"]), "Expected identical pixels")
    check((live / "report.html").is_file() and len(list((live / "diff").glob("*.png"))) == 4,
          "Missing report or heatmaps")

    # Simulate a renderer returning the wrong animation frame, independently of capture timing.
    alternate = root / "alternate"
    shutil.copytree(golden, alternate)
    source = alternate / "frames/texture-f000019.png"
    target = alternate / "frames/texture-f000002.png"
    original = fingerprint(golden / "frames" / target.name)
    check(original != fingerprint(source), "The fixed-step texture should rotate")
    offline = [*baseline, "--current", alternate]
    shutil.copyfile(source, target)
    run(root / "corrupt", *offline, expected=1)
    meta = alternate / "visual.json"
    data = json.loads(meta.read_text(encoding="utf-8"))
    data["images"][target.stem]["sha256"] = fingerprint(target)
    meta.write_text(json.dumps(data))
    mismatch = run(root / "different", *offline, expected=3)
    check(mismatch["counts"] == {"passed": 3, "regression": 1}, "Missed a changed frame")
    row = next(r for r in mismatch["rows"] if r["status"] == "regression")
    check(row["changed"] > 0 and row["rmse"] >= row["mae"] > 0 and row["bounds"], "Missing error statistics")
    run(root / "permitted", *offline, "--tolerance", "255", "--max-mae", "255")
    run(root / "global", *offline, "--tolerance", "255", "--max-mae", "0", expected=3)
    check(fingerprint(golden / "frames" / target.name) == original, "Reference was overwritten")

    data["images"][target.stem]["config"]["fps"] = 30
    meta.write_text(json.dumps(data))
    run(root / "incompatible", *offline, expected=1)
    (alternate / "frames/ibl-f000019.png").unlink()
    missing = run(root / "missing", *offline, expected=1)
    check(missing["counts"]["error"] == 2, "Bad reference or config silently skipped")
    wrong_size = root / "wrong-size.png"
    code = subprocess.run([EXE, "--compare-png", source, golden / "frames/ibl-f000002.png", wrong_size, "0"],
                          timeout=10).returncode
    check(code == 1 and not wrong_size.exists(), "Mismatched images were resized")
