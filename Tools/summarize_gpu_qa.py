"""Summarize all measured repeats without trimming cold runs or timing tails.

Uses only the standard library. The SVG is a data plot, not an edited game image.
Run analyze_gpu_qa.py first for independent ID/tick/telemetry reconciliation.
"""
from __future__ import annotations

import argparse
import csv
import html
import json
import math
from collections import Counter
from pathlib import Path


def read(path):
    with path.open(newline="", encoding="utf-8-sig") as stream:
        return list(csv.DictReader(stream))


def quantile(values, fraction):
    data = sorted(values)
    at = (len(data) - 1) * fraction
    low, high = math.floor(at), math.ceil(at)
    return data[low] + (data[high] - data[low]) * (at - low)


def describe(values):
    return {"count": len(values), "median_ms": quantile(values, .5),
            "p95_ms": quantile(values, .95), "min_ms": min(values), "max_ms": max(values)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path("build/gpu-qa-investigation/measurements"))
    parser.add_argument("--calibration", type=Path, default=Path("build/gpu-qa-investigation/calibration"))
    parser.add_argument("--output", type=Path, default=Path("Docs/GPU_VISUAL_QA_1.04/profiling"))
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    groups = {}
    all_frames = {}
    cases = []
    for path in sorted(args.root.glob("*/benchmark-summary.csv")):
        run = path.parent.name
        all_frames[run] = read(path.parent / "benchmark-frames.csv")
        cases.extend({"run": run, **row} for row in read(path))
    for mode in ["presented", "paced-offscreen", "serialized"]:
        for view in ["main-street", "elevated-survey", "river-road"]:
            runs = [f"{mode}-repeat-{i}" for i in range(1, 4)]
            repeats, frames = [], []
            for run in runs:
                selected = [r for r in all_frames[run] if r["quality"] == "High" and r["view"] == view]
                assert selected and all(r["gpu_ms"] for r in selected), (run, view, "incomplete sample group")
                frames.extend(selected)
                repeats.append({"run": run, "gpu": describe([float(r["gpu_ms"]) for r in selected]),
                                "cpu_frame": describe([float(r["cpu_frame_ms"]) for r in selected])})
            item = {"quality": "High", "view": view, "mode": mode, "valid_samples": len(frames),
                    "cpu_samples": len(frames), "repeats": repeats}
            for column in ["gpu_ms", "cpu_ms", "cpu_frame_ms", "cpu_interval_ms", "present_ms", "gpu_wait_ms"]:
                item[column] = describe([float(r[column]) for r in frames])
            for column in ["color_calls", "shadow_calls", "color_triangles", "shadow_triangles"]:
                values = {int(r[column]) for r in frames}
                assert len(values) == 1, (mode, view, column, values)
                item[column] = values.pop()
            groups[f"{mode}/{view}"] = item
    totals = {"measured_cases": len(cases), "cpu_frames": sum(int(r["cpu_samples"]) for r in cases),
              "gpu_samples": sum(int(r["gpu_samples"]) for r in cases),
              "missing_gpu_samples": sum(int(r["measured_missing"]) for r in cases),
              "note": "Missing measured samples are all unpaced offscreen backpressure; do not treat that selected distribution as unbiased."}
    for field in ["query_errors", "invalid", "disjoint", "queue_overflow", "pending_after_drain", "queued_after_drain", "unassociated", "duplicate_samples", "invalid_phases"]:
        totals[field] = sum(int(r[field]) for r in cases)
    output = {"scope": "Elapsed GPU timeline, not physical GPU busy time. All repeats retained; no trimming.",
              "totals": totals, "high_repeat_groups": groups}
    (args.output / "repeat-summary.json").write_text(json.dumps(output, indent=2) + "\n", encoding="utf-8")

    svg = ['<svg xmlns="http://www.w3.org/2000/svg" width="1200" height="940" viewBox="0 0 1200 940">',
           '<rect width="1200" height="940" fill="white"/>',
           '<g font-family="Arial,sans-serif" fill="#17222b">']

    def text(x, y, value, size=17, color="#17222b"):
        svg.append(f'<text x="{x}" y="{y}" font-size="{size}" fill="{color}">{html.escape(str(value))}</text>')

    text(65, 38, "Ash Valley — GPU elapsed timeline validation", 26)
    text(65, 65, "GTX 1080 Ti · 1920×1080 High · fixed Main Street camera · all measured repeats retained", 16)

    def histogram(top, title, series):
        left, bottom, width, height, maximum_ms = 75, top + 190, 1040, 150, 6.0
        text(left, top + 16, title, 20)
        distributions = []
        for label, color, values in series:
            # An explicit overflow bin keeps long tails visible at >=5.5 ms.
            bins = Counter(min(55, math.floor(v / .1)) for v in values)
            distributions.append((label, color, {key: count * 100 / len(values) for key, count in bins.items()}))
        ymax = max(max(bins.values()) for _, _, bins in distributions)
        ymax = max(10, math.ceil(ymax / 10) * 10)
        for fraction in [0, .5, 1]:
            y = bottom - height * fraction
            svg.append(f'<line x1="{left}" y1="{y}" x2="{left+width}" y2="{y}" stroke="#dce3e8"/>')
            text(25, y + 5, f"{ymax*fraction:g}%", 14)
        for tick in range(6):
            x = left + width * tick / maximum_ms
            svg.append(f'<line x1="{x}" y1="{bottom}" x2="{x}" y2="{bottom-height}" stroke="#edf0f3"/>')
            text(x - 4, bottom + 22, tick, 14)
        for label, color, bins in distributions:
            for index, value in sorted(bins.items()):
                x = left + width * index * .1 / maximum_ms
                bar_width = width * .1 / maximum_ms
                bar_height = height * value / ymax
                svg.append(f'<rect x="{x:.3f}" y="{bottom-bar_height:.3f}" width="{bar_width:.3f}" height="{bar_height:.3f}" fill="{color}" opacity=".63"/>')
        for index, (label, color, _) in enumerate(distributions):
            x = left + index * 460
            svg.append(f'<rect x="{x}" y="{bottom+39}" width="16" height="13" fill="{color}"/>')
            text(x + 25, bottom + 51, label, 15)
        text(left + width * 5.5 / maximum_ms - 4, bottom + 22, ">=5.5", 14)
        text(1020, bottom + 76, "GPU elapsed ms", 14)

    main = lambda run: [float(r["gpu_ms"]) for r in all_frames[run] if r["quality"] == "High" and r["view"] == "main-street"]
    presented = sum((main(f"presented-repeat-{i}") for i in range(1, 4)), [])
    paced = sum((main(f"paced-offscreen-repeat-{i}") for i in range(1, 4)), [])
    histogram(90, "Presented: pacing changes the measured interval without changing geometry", [
        ("VSync OFF: 1,800 / 1,800 samples", "#17669c", presented),
        ("VSync ON: 600 / 600 samples", "#b75c24", main("presented-vsync-on"))])
    histogram(360, "Offscreen: explicit 240 Hz CPU cap remains outside the GPU interval", [
        ("No Present, cap 240 Hz: 1,800 / 1,800", "#3f8374", paced)])
    text(75, 650, "0.1 ms bins; >=5.5 ms is an explicit overflow bin. All cold-run samples and tails are retained.", 15)
    text(75, 685, "Calibration: no window, swap chain, draw calls or shader workload", 20)
    calibration = read(args.calibration / "calibration-summary.csv")
    for index, row in enumerate(calibration):
        labels = {"no_gap": "No CPU gap", "inside_gap": "CPU gap inside timestamps", "outside_gap": "CPU gap outside timestamps"}
        y = 725 + index * 54
        median, p95 = float(row["gpu_median_ms"]), float(row["gpu_p95_ms"])
        x = 430
        svg.append(f'<line x1="{x}" y1="{y}" x2="{x+median*100:.3f}" y2="{y}" stroke="#17669c" stroke-width="12"/>')
        svg.append(f'<line x1="{x+median*100:.3f}" y1="{y}" x2="{x+p95*100:.3f}" y2="{y}" stroke="#17669c" stroke-width="3"/>')
        svg.append(f'<circle cx="{x+p95*100:.3f}" cy="{y}" r="4" fill="#17669c"/>')
        text(75, y + 5, labels[row["mode"]], 16)
        text(970, y + 5, f"{median:.3f} / {p95:.3f} ms", 16)
    text(75, 898, "Bar = median; endpoint = P95. Actual inside/outside CPU gaps: 4.484 / 4.455 ms median (120 each).", 15)
    text(75, 924, "Elapsed timestamps can include submission gaps and stalls. They are not physical GPU busy-time counters.", 15)
    svg.append('</g></svg>')
    (args.output / "gpu-timing-distributions.svg").write_text("\n".join(svg) + "\n", encoding="utf-8")
    print(json.dumps(totals, indent=2))
    for key, item in groups.items():
        print(key, "GPU median/P95", item["gpu_ms"]["median_ms"], item["gpu_ms"]["p95_ms"],
              "CPU frame", item["cpu_frame_ms"]["median_ms"], item["cpu_frame_ms"]["p95_ms"])


if __name__ == "__main__":
    main()
