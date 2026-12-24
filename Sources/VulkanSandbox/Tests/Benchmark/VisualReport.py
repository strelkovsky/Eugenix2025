"""Write a portable report with relative paths. No web server or JavaScript libraries required."""
from collections import Counter
import csv
from html import escape
import json

from RegressionCapture import capture_panel


def preview(path, label):
    return (f'<a href="{path}"><img loading="lazy" src="{path}" alt="{label}">'
            f'<small>{label} ↗</small></a>')


def card(row):
    key, status = row["key"], row["status"]
    title = escape(row["title"] or key)
    head = (f'<article data-status="{status}"><header><b>{title}</b><span>{status}</span></header>'
            f'<p>{key}</p>')
    if status == "error":
        return head + f'<p class="error">{escape(row["error"])}</p></article>'
    current = f"frames/{key}.png"
    if status == "recorded":
        return head + preview(current, "Recorded frame") + "</article>"

    reference = f"reference/{key}.png"
    diff = f"diff/{key}.png"
    box = " – ".join(str(tuple(row["bounds"][i:i + 2])) for i in (0, 2)) if row["bounds"] else "—"
    return head + f"""
<div class="pair">
  <div>
    <div class="wipe">
      <img loading="lazy" src="{current}" alt="Current">
      <img loading="lazy" src="{reference}" alt="Reference">
      <i></i>
    </div>
    <input type="range" min="0" max="100" value="50" aria-label="Reference visibility"
           oninput="this.previousElementSibling.style.setProperty('--split',this.value+'%')">
    <div class="labels"><a href="{reference}">Reference ↗</a><a href="{current}">Current ↗</a></div>
  </div>
  {preview(diff, 'RGB difference')}
</div>
<dl>
  <div><dt>Above tolerance</dt><dd>{row['changed']:,} px · {row['percent']:.5f}%</dd></div>
  <div><dt>MAE</dt><dd>{row['mae']:.5f}</dd></div>
  <div><dt>RMSE</dt><dd>{row['rmse']:.5f}</dd></div>
  <div><dt>Peak</dt><dd>{row['peak']}</dd></div>
  <div><dt>Bounds · {row['width']} × {row['height']}</dt><dd>{box}</dd></div>
</dl>{capture_panel(row)}</article>"""


def write_report(args, data, baseline, rows):
    def save(name, value):
        (args.out / name).write_text(json.dumps(value, indent=2, allow_nan=False, ensure_ascii=False) + "\n",
                                     encoding="utf-8")

    save("visual.json", data)
    counts = Counter(row["status"] for row in rows)
    limits = dict(tolerance=args.tolerance, max_percent=args.max_percent, max_mae=args.max_mae)
    save("comparison.json", dict(current=data["revision"], baseline=baseline and baseline["revision"],
                                 limits=limits, counts=counts, rows=rows))
    with (args.out / "summary.csv").open("w", newline="", encoding="utf-8") as out:
        writer = csv.DictWriter(out, fieldnames=list(dict.fromkeys(k for row in rows for k in row)))
        writer.writeheader()
        writer.writerows(rows)

    priority = {"regression": 0, "error": 1, "passed": 2, "recorded": 3}
    cards = "".join(card(row) for row in sorted(rows, key=lambda row: priority[row["status"]]))
    gpu = ", ".join(sorted({item["gpu"] for item in data["images"].values() if "gpu" in item}))
    heading = "Visual regression" if baseline else "Reference frames"
    description = ""
    if baseline:
        description = f"""<p>Baseline {escape(baseline['revision'])} · {escape(baseline['created'])}</p>
<p>Blue shows differences up to {args.tolerance}/255. Red to yellow marks larger changes.
Allowed area {args.max_percent:g}% · Maximum MAE {args.max_mae:g}/255.</p>"""
    filters = "".join(f'<button data-status="{s}">{n} {s}</button>' for s, n in counts.items())
    page = f"""<!doctype html>
<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>VulkanSandbox · {heading}</title>
<style>
*{{box-sizing:border-box}} body{{margin:auto;max-width:1280px;padding:32px 4%;background:#0b1220;color:#e4edf8;
font:15px/1.5 Segoe UI,sans-serif;font-variant-numeric:tabular-nums}}
h1{{font-size:30px;margin:6px 0}}p,dt{{color:#a7b9d1;margin:4px 0;overflow-wrap:anywhere}}
a,small{{color:#99cbff;text-decoration:none}}small{{display:block;margin-top:8px}}
nav,header,.labels,dl{{display:flex;gap:12px;flex-wrap:wrap;justify-content:space-between}}
nav{{position:sticky;top:0;padding:16px 0;background:#0b1220;z-index:2;justify-content:flex-start}}
button,input[type=search]{{border:1px solid #394d69;background:#141f31;color:inherit;padding:8px 14px;border-radius:8px}}
button{{cursor:pointer}}button.active{{border-color:#6edfc7}}input[type=search]{{margin-left:auto}}
article{{background:#141f31;padding:20px;margin:0 0 22px;border:1px solid #293852;border-radius:12px}}
header{{font-size:18px}}span,button[data-status=passed],strong{{color:#6edfc7}}
.error,[data-status=regression] span,button[data-status=regression],button[data-status=error],[data-status=error] span{{color:#ffac9f}}
img{{display:block;width:100%;height:auto;background:black}}article>a{{display:block;max-width:800px;margin:16px auto 0}}
.pair{{display:grid;grid-template-columns:1fr 1fr;gap:16px;margin-top:16px}}
.wipe{{--split:50%;position:relative}}.wipe img+img{{position:absolute;inset:0;clip-path:inset(0 calc(100% - var(--split)) 0 0)}}
i{{position:absolute;left:var(--split);top:0;bottom:0;border-left:1px solid white}}
input[type=range]{{width:100%;accent-color:#6edfc7;margin:8px 0}}dd{{margin:0}}dl{{margin:18px 0 0}}
@media(max-width:760px){{.pair{{grid-template-columns:1fr}}}}
</style>
<strong>VULKAN SANDBOX</strong><h1>{heading}</h1>
<p>{escape(gpu)} · {escape(data['created'])}</p><p>Git {escape(data['revision'])}</p>{description}
<nav><button class="active" data-status="">All {len(rows)}</button>{filters}
<input type="search" placeholder="Find a sample" aria-label="Find a sample"></nav>
{cards}
<script>
const search = document.querySelector('input[type=search]');
const buttons = document.querySelectorAll('button');
function filter() {{
    const status = document.querySelector('button.active').dataset.status;
    for (const item of document.querySelectorAll('article')) {{
        item.hidden = (status && status !== item.dataset.status) ||
            !item.textContent.toLowerCase().includes(search.value.toLowerCase());
    }}
}}
for (const button of buttons) button.onclick = () => {{
    buttons.forEach(b => b.classList.toggle('active', b === button));
    filter();
    window.scrollTo(0, 0);
}};
search.oninput = filter;
</script></html>"""
    (args.out / "report.html").write_text(page, encoding="utf-8")
    print(" | ".join(f"{n} {status}" for status, n in counts.items()))
