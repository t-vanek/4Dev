"""Summarize TCLIENT_FRAME_CSV captures using time windows, not frame counts."""
import argparse
import csv
import math
import statistics
import sys
from pathlib import Path


def summarize(path, start, end):
    elapsed = 0
    times, draws, bindings, transforms = [], [], [], []
    skipped = failures = slow = uploads = 0
    with path.open(newline="") as stream:
        for row in csv.DictReader(stream):
            frame = int(row["frame_us"])
            elapsed += frame
            if elapsed >= end:
                break
            if elapsed < start:
                continue
            times.append(frame)
            draws.append(int(row["draws"]))
            bindings.append(int(row["texture_bindings"]))
            transforms.append(int(row["uv_builds"]))
            skipped += int(row["skipped"])
            failures = max(failures, int(row["texture_failures"]))
            uploads += int(row["texture_uploads"])
            slow += frame > 1_000_000 / 60

    if not times or elapsed < start or (math.isfinite(end) and elapsed < end):
        raise ValueError("capture does not cover the requested time window")
    times.sort()
    median = statistics.median
    return (path.name, len(times), median(times) / 1000,
            times[math.ceil(0.99 * len(times)) - 1] / 1000,
            slow, median(draws), median(bindings), median(transforms),
            uploads, skipped, failures)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", nargs="+", type=Path)
    parser.add_argument("--start", type=float, default=0, help="first second to include")
    parser.add_argument("--end", type=float, default=math.inf, help="stop before this second")
    args = parser.parse_args()
    if not 0 <= args.start < args.end:
        parser.error("Expected 0 <= start < end")
    print("file,frames,median_ms,p99_ms,over_16.67ms,median_draws,median_bindings,"
          "median_uv_builds,total_uploads,total_skips,peak_failures")
    writer = csv.writer(sys.stdout, lineterminator="\n")
    for path in args.captures:
        try:
            result = summarize(path, args.start * 1_000_000, args.end * 1_000_000)
        except (OSError, KeyError, TypeError, ValueError) as error:
            parser.error(f"{path}: {error}")
        writer.writerow(result)


if __name__ == "__main__":
    main()
