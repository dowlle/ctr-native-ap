"""Summarize recent CTR presentation intervals by scene and connection."""
import argparse
import csv
from collections import defaultdict
from math import ceil
from statistics import median


def report(stream):
    groups = defaultdict(list)
    for row in csv.DictReader(stream):
        if int(row["swaps"]) != 1 or float(row["interval_ms"]) <= 0:
            continue
        key = (row["mode"], row["level"], row["paused"], row["connected"])
        groups[key].append(row)
    for key, rows in sorted(groups.items()):
        rows.sort(key=lambda r: float(r["interval_ms"]))
        times = [float(r["interval_ms"]) for r in rows]
        worst = rows[-1]
        mode, level, paused, online = key
        yield dict(mode=mode, level=level, paused=paused, connected=online, frames=len(times),
                   **{f"p{q}_ms": times[ceil(len(times) * q / 100) - 1] for q in (50, 95, 99)},
                   max_ms=times[-1], **{f"above_{t}": sum(v > t for v in times) for t in (40, 50, 100)},
                   worst_loop=worst["loop"], worst_cpu=worst["cpu_index"], worst_gpu=worst["gpu_index"],
                   **{f"worst_{col}": worst[col] for col in
                      ("ap_ms", "preflight_ms", "render_ms", "submit_ms", "swap_ms", "vsync_ms",
                       "audio_ms", "journal_ms", "catchups", "rebases") if col in worst})


def compare(before, after):
    """Keep independent runs equally weighted and mark non-matching scenes."""
    def collect(runs):
        groups = defaultdict(list)
        for run in runs:
            for row in run:
                groups[tuple(row[k] for k in ("mode", "level", "paused", "connected"))].append(row)
        return groups

    left, right = collect(before), collect(after)
    for key in sorted(left.keys() | right.keys()):
        a, b = left[key], right[key]
        result = dict(zip(("mode", "level", "paused", "connected"), key))
        result.update(before_runs=len(a), after_runs=len(b),
                      before_frames=sum(x["frames"] for x in a), after_frames=sum(x["frames"] for x in b))
        if not a or not b:
            yield dict(result, status="unmatched")
            continue
        for field in ("p50_ms", "p95_ms", "p99_ms", "max_ms", "above_40", "above_50", "above_100"):
            def value(rows):
                if field.startswith("above"):
                    return median(r[field] * 1000 / r["frames"] for r in rows)
                return median(r[field] for r in rows)
            label = field + ("_per_1000" if field.startswith("above") else "")
            old, new = value(a), value(b)
            result["before_" + label] = round(old, 3)
            result["after_" + label] = round(new, 3)
            result["delta_" + label] = round(new - old, 3)
        yield result


def read(path):
    with open(path, newline="", encoding="utf-8") as source:
        return list(report(source))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", nargs="+", help="one capture, or baseline runs when comparing")
    parser.add_argument("--against", nargs="+", help="candidate runs on the same route and settings")
    args = parser.parse_args()
    if args.against:
        results = compare(map(read, args.capture), map(read, args.against))
    elif len(args.capture) == 1:
        results = read(args.capture[0])
    else:
        parser.error("Use --against for comparisons")
    for result in results:
        print(" ".join(f"{key}={value}" for key, value in result.items()))
