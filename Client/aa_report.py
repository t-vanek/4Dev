"""Report the 4.11 orbit capture, keeping the GPU timeline separate from CPU delivery."""
import csv
import math
from pathlib import Path
from statistics import median
import sys


def p99(us):
    return sorted(us)[math.ceil(len(us) * 0.99) - 1] / 1000


def collect(rows):
    # A query may arrive during the next pre-roll. Associate it with the
    # original submission before filtering and ignore repeated deliveries.
    gpu = {}
    groups = {}
    for row in rows:
        if row.get("valid") not in ("0", "1"):
            continue  # possible partial tail while the capture is open
        value = int(row["gpu_sample_us"])
        if value > 0:
            gpu.setdefault(int(row["gpu_sample_frame"]), value)
        if row["valid"] == "1":
            key = int(row["run"]), int(row["attempt"])
            groups.setdefault(key, []).append((
                int(row["orbit_us"]), int(row["submitted"]), int(row["frame_us"]),
                int(row["aa"]), int(row["draws"]), int(row["texture_failures"]),
                int(row["skipped"]), int(row["player_draws"]),
                (row["map"], row["x"], row["z"], row["yaw"], row["pitch"], row["zoom"]),
                (row["width"], row["height"], row["profile"], row["exposure"],
                 row["pace_limit"], row["world"], row["foreground"])))
    results = []
    for (run, attempt), group in groups.items():
        if group[-1][0] < 60_000_000:
            continue
        if not (1 <= run <= 12 and group[0][0] < 0):
            raise ValueError(f"Chybí zahřátí v průchodu {run}.")
        if any(b[1] != a[1] + 1 or b[0] < a[0] for a, b in zip(group, group[1:])):
            raise ValueError(f"Nesouvislý záznam v průchodu {run}.")
        measured = [r for r in group if 0 <= r[0] < 60_000_000]
        size = ("3440", "1440") if run <= 6 else ("1920", "1080")
        expected = size + ("3", "100", "144", "1", "1")
        mode = 1 if run % 2 else 2
        if not measured or any(r[3] != mode or r[9] != expected for r in measured):
            raise ValueError(f"Nesouhlasí podmínky v průchodu {run}.")
        anchors = {r[8] for r in measured}
        if len(anchors) != 1:
            raise ValueError(f"Změna polohy nebo kamery v průchodu {run}.")
        times = [r[2] for r in measured]
        samples = [gpu[r[1]] for r in measured if r[1] in gpu]
        if not samples:
            raise ValueError(f"Chybí GPU dotazy v průchodu {run}.")
        results.append(dict(
            run=run, attempt=attempt, size=" × ".join(size), mode=("FXAA", "SMAA")[mode - 1],
            anchor=anchors.pop(), frames=len(times), samples=len(samples),
            start=measured[0][1], end=measured[-1][1], seconds=sum(times) / 1e6,
            fps=1e6 * len(times) / sum(times), frame=p99(times), gpu=p99(samples),
            median_gpu=median(samples) / 1000, worst=max(times) / 1000,
            above16=sum(t > 16670 for t in times), above100=sum(t > 100000 for t in times),
            draws=median(r[4] for r in measured), failures=sum(r[5] for r in measured),
            skipped=sum(r[6] for r in measured), player_errors=sum(r[7] != 1 for r in measured)))
    return results


def compare(results):
    for start in (1, 7):
        group = [r for r in results if start <= r["run"] < start + 6]
        if [r["run"] for r in group] != list(range(start, start + 6)):
            continue
        if len({r["anchor"] for r in group}) != 1:
            raise ValueError(f"Rozdílná trasa v sérii od průchodu {start}.")
        for metric in ("gpu", "frame", "median_gpu", "fps"):
            fxaa = median(r[metric] for r in group[::2])
            smaa = median(r[metric] for r in group[1::2])
            yield group[0]["size"], metric, fxaa, smaa, smaa - fxaa


def read(path):
    with open(path, newline="") as stream:
        rows = csv.DictReader(stream)
        if "orbit_us" not in (rows.fieldnames or ()):
            raise ValueError("Chybí měření orbit.")
        return collect(rows)


if __name__ == "__main__":
    results = sorted(
        (row for prefix in sys.argv[1:] for row in read(Path(prefix + "-frames.csv"))),
        key=lambda r: r["run"])
    print("Běh | Rozlišení | AA | FPS | P99 snímku a GPU v ms | nad 16,67 a 100 ms | vzorky GPU / snímky")
    for r in results:
        print("{run:2} | {size} | {mode} | {fps:.2f} | {frame:.3f} {gpu:.3f} | "
              "{above16} {above100} | {samples} / {frames}".format(**r))
    print("Mediány tří průchodů, FXAA, SMAA a rozdíl SMAA − FXAA")
    for size, metric, a, b, delta in compare(results):
        print(f"{size} | {metric} | {a:.3f} | {b:.3f} | {delta:+.3f}")
    if [r["run"] for r in results] not in (list(range(1, 7)), list(range(7, 13)), list(range(1, 13))):
        sys.exit("Měření není kompletní.")
