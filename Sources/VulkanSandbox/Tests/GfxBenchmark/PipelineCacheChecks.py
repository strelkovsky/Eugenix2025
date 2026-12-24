"""Exercise VulkanSandbox's application cache across processes, or measure Bistro startup."""

import argparse
import csv
from pathlib import Path
import re
import statistics
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from PerformanceTuning import environment, extract


def run(exe, folder, mode="disk", sample="81"):
    env = environment("performance", lighting="pbr")
    env.update(EUGENIX_VK_PIPELINE_CACHE=mode, EUGENIX_VK_PIPELINE_CACHE_DIR=str(folder))
    app = subprocess.run([exe, sample, "--frames", "90" if sample == "81" else "5"],
                         env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
    log = app.stdout
    if app.returncode or any(s in log for s in ("[Error]", "VUID-", "SYNC-HAZARD", "ERROR VALIDATION")):
        raise RuntimeError(log[-3500:])
    cache = extract(r"Pipeline cache (\w+) \| feedback (\w+) \| loaded (\d+) bytes \| init ([\d.]+) ms", log)
    saved = re.search(r"Pipeline cache (?:saved|unchanged) (\d+) bytes \| shutdown ([\d.]+) ms", log)
    first = extract(r"Startup first present ([\d.]+) ms", log)
    row = dict(mode=cache[1], feedback=cache[2], loaded=int(cache[3]), init_ms=float(cache[4]),
               first_ms=float(first[1]), disk_bytes=int(saved[1]) if saved else 0,
               rewritten=bool(saved and "unchanged" not in saved[0]),
               save_ms=float(saved[2]) if saved else 0)
    if sample == "81" and row["feedback"] != "on":
        raise RuntimeError("Missing pipeline feedback on Vulkan 1.3")
    for kind in ("graphics", "compute"):
        match = extract(rf"Pipeline total {kind} \| (\d+) creates \| (\d+) valid \| (\d+) hits "
                        r"\| CPU ([\d.]+) ms \| driver ([\d.]+) ms", log)
        count, valid, hits = map(int, match.group(1, 2, 3))
        required = sample == "81" or kind == "graphics"
        if not (0 <= hits <= valid <= count) or (required and not count):
            raise RuntimeError(match[0])
        if (row["mode"] == "off" and hits) or (row["feedback"] == "off" and valid):
            raise RuntimeError(match[0])
        for key, value in zip(("count", "valid", "hits", "cpu_ms", "driver_ms"),
                              (count, valid, hits, float(match[4]), float(match[5]))):
            row[kind + "_" + key] = value
    row["cpu_ms"] = round(row["graphics_cpu_ms"] + row["compute_cpu_ms"], 3)
    print(sample, row, flush=True)
    return row


def verify(exe, root):
    directory = root / "cache"
    cold = run(exe, directory)
    if cold["mode"] != "disk" or cold["loaded"] or cold["disk_bytes"] < 32 or not cold["rewritten"]:
        raise RuntimeError("Missing cold cache")
    warm = run(exe, directory)
    if warm["loaded"] != cold["disk_bytes"] or not warm["disk_bytes"]:
        raise RuntimeError("Did not reuse cache")
    # Drivers may report no hits or even omit valid feedback. Do not require a speedup.
    path, = directory.glob("*.vkcache")
    blob = bytearray(path.read_bytes())
    blob[-1] ^= 1
    path.write_bytes(blob)
    repaired = run(exe, directory, sample="2")
    if repaired["loaded"] or not repaired["rewritten"] or path.read_bytes() == blob:
        raise RuntimeError("Damaged cache was not replaced")
    path.write_bytes(b"short")
    repaired = run(exe, directory, sample="3")
    if repaired["loaded"] or not repaired["rewritten"] or list(directory.glob("*.tmp")):
        raise RuntimeError("Truncated cache was not replaced cleanly")
    for mode in ("off", "memory"):
        folder = root / mode
        sample = run(exe, folder, mode, "2")
        if sample["mode"] != mode or sample["loaded"] or sample["disk_bytes"] or folder.exists():
            raise RuntimeError(f"Unexpected disk activity in mode {mode}")
    blocked = root / "file"
    blocked.write_bytes(b"keep")
    if run(exe, blocked, sample="2")["mode"] != "memory" or blocked.read_bytes() != b"keep":
        raise RuntimeError("Missing in-memory fallback")


def benchmark(exe, root, runs, output):
    # Prime assets and the driver's own caches separately from our application cache.
    run(exe, root / "prime", "off")
    rows = []
    for index in range(runs):
        directory = root / str(index)
        order = ["cold", "warm"]
        order.insert(0 if index % 2 == 0 else 2, "off")
        for case in order:
            row = run(exe, directory, "off" if case == "off" else "disk")
            if (case == "warm") != bool(row["loaded"]) or (case != "off" and not row["disk_bytes"]):
                raise RuntimeError(f"Unexpected cache state for {case}")
            rows.append(dict(run=index + 1, case=case, **row))
    with output.open("x", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=rows[0].keys())
        writer.writeheader()
        writer.writerows(rows)
    for case in ("off", "cold", "warm"):
        print(case, {key: statistics.median(r[key] for r in rows if r["case"] == case)
                     for key in ("first_ms", "init_ms", "cpu_ms", "graphics_hits", "compute_hits", "save_ms")})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe")
    parser.add_argument("--csv", type=Path, help="Measure independent launches instead of running checks")
    parser.add_argument("--runs", type=int, default=3, choices=range(1, 11))
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="Vulkan pipeline cache ") as tmp:
        if args.csv:
            benchmark(args.exe, Path(tmp), args.runs, args.csv)
        else:
            verify(args.exe, Path(tmp))
