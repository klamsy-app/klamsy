#!/usr/bin/env python3
"""Build visual-report/index.html from report.json produced by tst_visual."""
from __future__ import annotations

import argparse
import html
import json
from pathlib import Path


def coverage_table(cov: dict) -> str:
    screens = cov.get("screens") or []
    if not screens:
        return "<p>No coverage data.</p>"
    # Aggregate screen × rotation × theme if present; else list screens.
    rows = []
    for s in screens:
        sid = html.escape(str(s.get("id", s.get("screen", ""))))
        ok = s.get("passed", s.get("ok", True))
        status = "PASS" if ok else "FAIL"
        cls = "pass" if ok else "fail"
        detail = html.escape(str(s.get("message", s.get("detail", ""))))
        rot = html.escape(str(s.get("rotation", "")))
        theme = html.escape(str(s.get("theme", "")))
        rows.append(
            f'<tr class="{cls}"><td>{status}</td><td>{sid}</td><td>{rot}</td>'
            f"<td>{theme}</td><td>{detail}</td></tr>"
        )
    missing = cov.get("missingInventory") or []
    missing_cases = cov.get("missingCases") or []
    unnamed = cov.get("unnamed") or []
    extra = (
        f"<p>missingInventory: {html.escape(', '.join(missing)) or '—'}</p>"
        f"<p>missingCases: {html.escape(', '.join(missing_cases)) or '—'}</p>"
        f"<p>unnamed: {html.escape(', '.join(unnamed)) or '—'}</p>"
    )
    return (
        "<h2>Coverage (screen × rotation × theme)</h2>"
        + extra
        + "<table><thead><tr><th>Status</th><th>Screen</th><th>Rot</th>"
        "<th>Theme</th><th>Detail</th></tr></thead><tbody>"
        + "".join(rows)
        + "</tbody></table>"
    )


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("report_dir", type=Path)
    args = ap.parse_args()
    report_path = args.report_dir / "report.json"
    data = json.loads(report_path.read_text(encoding="utf-8"))
    cases = data.get("cases", [])
    passed = data.get("passed", sum(1 for c in cases if c.get("passed")))
    failed = data.get("failed", sum(1 for c in cases if not c.get("passed")))
    total = data.get("total", len(cases))
    det = data.get("determinismPass", True)
    cov = data.get("coverage") or {}
    cov_ok = cov.get("passed", True) if cov else True
    time_sec = data.get("totalTimeSec", data.get("totalTimeMs", 0) and data.get("totalTimeMs", 0) / 1000)
    platform = data.get("platform", "offscreen")

    rows = []
    for c in cases:
        cid = html.escape(c.get("id", ""))
        group = html.escape(c.get("group", ""))
        ok = bool(c.get("passed"))
        msg_raw = str(c.get("message", ""))
        status = "PASS" if ok else "FAIL"
        if c.get("expectedFail"):
            if msg_raw.startswith("xpass-uncompared"):
                status = "XPASS-UNCOMPARED"
            elif msg_raw.startswith("xpass"):
                status = "XPASS"
            elif msg_raw.startswith("expected-fail"):
                status = "XFAIL"
            else:
                status = "XFAIL" if ok else "FAIL"
        cls = "pass" if ok else "fail"
        if status == "XPASS":
            cls = "xpass"
        elif status == "XPASS-UNCOMPARED":
            cls = "xpass-uncompared"
        elif status == "XFAIL":
            cls = "xfail"
        msg = html.escape(msg_raw)
        fail_id = c.get("id", "")
        tri = args.report_dir / "failures" / fail_id / "triptych.png"
        img = ""
        if not ok and tri.is_file():
            rel = html.escape(f"failures/{fail_id}/triptych.png")
            img = f'<div class="tri"><img src="{rel}" alt="triptych"/></div>'
        rows.append(
            f'<tr class="{cls}"><td>{status}</td><td>{group}</td><td>{cid}</td>'
            f"<td>{msg}</td></tr>"
            + (f'<tr class="{cls} detail"><td colspan="4">{img}</td></tr>' if img else "")
        )

    cov_html = coverage_table(cov) if cov else ""

    body = f"""<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8"/>
<title>Visual report</title>
<style>
body {{ font-family: ui-sans-serif, system-ui, sans-serif; margin: 1.5rem; background: #f6f6f4; color: #1a1a1a; }}
h1 {{ font-size: 1.4rem; }}
h2 {{ font-size: 1.1rem; margin-top: 2rem; }}
.summary {{ margin: 1rem 0 1.5rem; }}
table {{ border-collapse: collapse; width: 100%; background: #fff; margin-bottom: 1.5rem; }}
th, td {{ border: 1px solid #ddd; padding: 0.4rem 0.6rem; text-align: left; vertical-align: top; font-size: 0.9rem; }}
tr.pass td:first-child {{ color: #0a7a2f; font-weight: 600; }}
tr.fail td:first-child {{ color: #b00020; font-weight: 600; }}
tr.xpass td:first-child {{ color: #0a5a7a; font-weight: 600; }}
tr.xpass-uncompared td:first-child {{ color: #a05a00; font-weight: 600; }}
tr.xfail td:first-child {{ color: #6a6a00; font-weight: 600; }}
.tri img {{ max-width: 100%; height: auto; border: 1px solid #ccc; }}
.bad {{ color: #b00020; }}
.good {{ color: #0a7a2f; }}
</style>
</head>
<body>
<h1>Visual screenshot report</h1>
<div class="summary">
  <div>Platform: {html.escape(str(platform))} · Total: {total} ·
  <span class="good">passed {passed}</span> ·
  <span class="{'bad' if failed else 'good'}">failed {failed}</span> ·
  time {html.escape(str(time_sec))}s</div>
  <div>Determinism: <span class="{'good' if det else 'bad'}">{'pass' if det else 'FAIL'}</span></div>
  <div>Coverage: <span class="{'good' if cov_ok else 'bad'}">{'pass' if cov_ok else 'FAIL'}</span></div>
</div>
{cov_html}
<h2>Cases</h2>
<table>
<thead><tr><th>Status</th><th>Group</th><th>Case</th><th>Message</th></tr></thead>
<tbody>
{''.join(rows)}
</tbody>
</table>
</body>
</html>
"""
    (args.report_dir / "index.html").write_text(body, encoding="utf-8")
    print(f"Wrote {args.report_dir / 'index.html'}")


if __name__ == "__main__":
    main()
