"""VulkanSandbox frame statistics, comparison policy and offline reports."""
import csv
from html import escape
import json
import math
from statistics import fmean, median

from RegressionCapture import capture_panel

TIMES = ("frame_ms", "cpu_ms", "gpu_ms")
COUNTERS = ("draw_calls", "draws", "triangles", "instances", "dispatches", "passes")
DEVICE = ("width", "height", "in_flight", "present_mode", "gpu", "vendor_id", "device_id",
          "driver", "build", "validation")
GATES = ("gpu_ms", "gpu_ms_p95", "cpu_ms", "cpu_ms_p95")


def read_frames(path, case):
    values = {k: [] for k in TIMES + COUNTERS}
    device = None
    with path.open(newline="", encoding="utf-8") as stream:
        for index, row in enumerate(csv.DictReader(stream), case["warmup"]):
            if None in row or None in row.values() or int(row["frame"]) != index:
                raise ValueError(f"Invalid frame sequence at {index}")
            metadata = {k: row[k] for k in DEVICE}
            if device and metadata != device:
                raise ValueError("Inconsistent device or resolution")
            device = metadata
            for key, series in values.items():
                if key == "gpu_ms" and not row[key]:
                    continue
                value = float(row[key])
                if value < 0 or not math.isfinite(value):
                    raise ValueError(f"Invalid {key} at {index}")
                series.append(value)

    if not device or len(values["frame_ms"]) != case["frames"] or int(device["in_flight"]) != case["in_flight"]:
        raise ValueError("Unexpected frame count or frames in flight")
    if len(values["gpu_ms"]) not in (0, case["frames"]):
        raise ValueError("Incomplete GPU timestamp coverage")
    result = {}
    for key, series in values.items():
        result[key] = fmean(series) if series else None
        if key in TIMES:
            ordered = sorted(series)
            for p in (50, 95, 99):
                result[f"{key}_p{p}"] = ordered[math.ceil(p * len(series) / 100) - 1] if series else None
    if not result["frame_ms"]:
        raise ValueError("Zero elapsed time")
    result["fps"] = 1000 / result["frame_ms"]
    return device, result


def aggregate(runs):
    if len({r["gpu_ms"] is None for r in runs}) != 1:
        raise ValueError("GPU timestamps changed availability between runs")
    return {k: median(r[k] for r in runs) if v is not None else None for k, v in runs[0].items()}


def compare(current, baseline, percent, floor_ms):
    old = baseline["cases"] if baseline else {}
    rows = []
    for name in dict.fromkeys([*current["cases"], *old]):
        case = current["cases"].get(name, {})
        ref = old.get(name, {})
        row = dict(name=name, status="measured", detail="", **case.get("metrics", {}))
        row["sample"] = case.get("config", {}).get("sample", "")
        row["title"] = case.get("title", "")
        rows.append(row)
        if "error" in case:
            row.update(status="failed", detail=case["error"])
            continue
        if not baseline:
            continue
        if not case or not ref or "error" in ref:
            row.update(status="incompatible", detail="Missing case or failed baseline")
            continue
        mismatches = []
        for left, right in ((current["settings"], baseline["settings"]),
                            (case["config"], ref["config"]), (case["device"], ref["device"])):
            mismatches.extend(k for k in sorted(left.keys() | right.keys()) if left.get(k) != right.get(k))
        if (row["gpu_ms"] is None) != (ref["metrics"]["gpu_ms"] is None):
            mismatches.append("GPU timestamps")
        if mismatches:
            row.update(status="incompatible", detail=", ".join(mismatches))
            continue
        slower, faster = [], []
        largest_increase = 0
        for key in (*GATES, "frame_ms", "fps"):
            before, after = ref["metrics"][key], row[key]
            row[key + "_baseline"] = before
            if before is None:
                continue
            delta = after - before
            row[key + "_pct"] = 100 * delta / before if before else None
            if key in GATES and abs(delta) > max(floor_ms, before * percent / 100):
                (slower if delta > 0 else faster).append(f"{key} {delta:+.3f} ms")
                if delta > largest_increase:
                    largest_increase = delta
                    row["regression_metric"] = key
        status = "regression" if slower else "improved" if faster else "stable"
        row.update(status=status, detail=", ".join(slower + faster))
    return rows


def fmt(value):
    return "—" if value is None else f"{value:,.3f}"


def timing(row, key):
    delta = row.get(key + "_pct")
    note = "" if delta is None else f"<small>{delta:+.1f}% vs {fmt(row[key + '_baseline'])}</small>"
    return f"<td>{fmt(row.get(key))}{note}</td>"


def write_report(folder, report, rows, baseline, percent, floor_ms):
    def save(name, value):
        (folder / name).write_text(json.dumps(value, indent=2, allow_nan=False, ensure_ascii=False) + "\n",
                                   encoding="utf-8")

    save("results.json", report)
    if baseline:
        save("comparison.json", dict(baseline=baseline["revision"], current=report["revision"],
                                     percent=percent, ms=floor_ms, rows=rows))
    with (folder / "summary.csv").open("w", newline="", encoding="utf-8") as out:
        writer = csv.DictWriter(out, fieldnames=list(dict.fromkeys(k for row in rows for k in row)))
        writer.writeheader()
        writer.writerows(rows)

    cards, index = [], []
    max_gpu = max((row.get("gpu_ms") or 0 for row in rows), default=0) or 1
    for i, row in enumerate(rows):
        case = report["cases"].get(row["name"], {})
        name = escape(row["name"])
        status = row["status"]
        title = escape(row["title"] or name)
        width = 100 * (row.get("gpu_ms") or 0) / max_gpu
        index.append(f'<tr><th><a href="#case-{i}">{name}</a><small>{title}</small></th>'
                     f'<td class="{status}">{status}</td><td>{fmt(row.get("fps"))}</td>'
                     f'<td>{fmt(row.get("cpu_ms"))}</td><td>{fmt(row.get("gpu_ms"))}'
                     f'<div class="bar" style="width:{width:.2f}%"></div></td></tr>')
        spec = case.get("config", {})
        device = case.get("device", {})
        description = ""
        if device:
            description = (f"#{spec['sample']} &nbsp; {device['width']} × {device['height']} &nbsp; "
                           f"{spec['warmup']} + {spec['frames']} frames &nbsp; {device['build']} &nbsp; "
                           f"{device['gpu']} &nbsp; Driver {device['driver']}")
        head = f'<h2 id="case-{i}">{name} <span class="{status}">{status}</span></h2>'
        if title != name:
            head += f"<p>{title}</p>"
        detail = f'<p class="note">{escape(row["detail"])}</p>' if row["detail"] else ""
        if "metrics" not in case:
            cards.append(f"<section>{head}{detail}</section>")
            continue
        table = []
        for label, key in zip(("Frame", "CPU record", "GPU"), TIMES):
            cells = "".join(timing(row, key + suffix) for suffix in ("", "_p50", "_p95", "_p99"))
            table.append(f'<tr><th>{label}</th>{cells}</tr>')
        fps = " · ".join(f"{r['fps']:.1f}" for r in case["runs"])
        counters = " &nbsp; · &nbsp; ".join(f"{fmt(row[k])} {k.replace('_', ' ')}" for k in COUNTERS)
        reference = f" · Baseline {row['fps_baseline']:.1f} FPS" if "fps_baseline" in row else ""
        cards.append(f"""<section>{head}<p>{escape(description).replace('&amp;nbsp;', '&nbsp;')}</p>
            <strong>{row['fps']:.1f} FPS{reference}</strong><p>Runs &nbsp; {fps}</p>
            <table><thead><tr><th>Time, ms</th><th>Mean</th><th>P50</th><th>P95</th><th>P99</th></tr></thead>
            <tbody>{''.join(table)}</tbody></table><p>{counters}</p>{detail}
            {capture_panel(row)}<a href="#overview">Back to overview ↑</a></section>""")

    label = escape(report["label"])
    subtitle = f"Against {escape(baseline['label'])}" if baseline else "Standalone run"
    document = f"""<!doctype html>
<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>VulkanSandbox · {label}</title>
<style>
body{{margin:0 auto;padding:36px 5%;max-width:1060px;background:#0b1220;color:#e4edf8;font:15px/1.5 Segoe UI,sans-serif}}
header{{color:#6edfc7;letter-spacing:2px;font-weight:600}}h1{{font-size:30px;margin:12px 0 0}}
section{{margin-top:24px;padding:22px 26px;background:#141f31;border:1px solid #293852;border-radius:12px;overflow:auto}}
h2{{margin:0;font-size:21px}}span{{font-size:13px;font-weight:500;float:right;padding:3px 12px;border-radius:16px;background:#263a54}}
.regression,.failed{{color:#ffac9f}}.stable,.improved{{color:#6edfc7}}.incompatible{{color:#ffd090}}
p{{color:#a7b9d1;margin:7px 0;overflow-wrap:anywhere}}strong{{display:block;margin-top:18px;font-size:25px}}
table{{width:100%;margin:16px 0;border-collapse:collapse;font-variant-numeric:tabular-nums}}
th,td{{border-bottom:1px solid #31425a;text-align:right;padding:7px}}th:first-child{{text-align:left}}
thead,small{{color:#99bbdc}}small{{display:block}}.note{{color:#ffda9d}}
a{{color:#98cbff;text-decoration:none}}a:hover{{text-decoration:underline}}
.bar{{margin:3px 0 0 auto;background:#6edfc7;height:3px}}#overview th small{{font-weight:400}}
#overview td:last-child{{min-width:120px}}#overview tr:hover{{background:#1b2b42}}
</style>
<header>VULKAN SANDBOX &nbsp; / &nbsp; BENCHMARKS</header><h1>{label}</h1>
<p>{subtitle} · {escape(report['created'])} · {int(report['settings']['repeat'])} runs per case</p>
<p>Git {escape(report['revision'])} · EXE {escape(report['executable_sha256'][:12])}</p>
<p>Median of per-run statistics. CPU and GPU mean or P95 must change by more than both {percent:g}% and {floor_ms:g} ms
to flag a difference. Missing GPU timestamps appear as —.</p>
<section id="overview"><h2>Overview · {len(rows)} cases</h2>
<table><thead><tr><th>Workload</th><th>Status</th><th>FPS</th><th>CPU record, ms</th><th>GPU, ms</th></tr></thead>
<tbody>{''.join(index)}</tbody></table></section>
{''.join(cards)}</html>"""
    (folder / "report.html").write_text(document, encoding="utf-8")
