"""Compare identical batch workloads across the scalar and both SIMD builds."""

import argparse
import csv
import io
import json
import math
from pathlib import Path
import platform
import statistics
import time

from RunBlackboardBenchmark import cpu_model
from RunHtnSimdBenchmark import pin_to_cpu, rotated_order, run, write_csv


WORKLOADS = ("literal_bool", "blackboard_bool", "blackboard_float", "short_circuit")
LANES = (1, 8, 65, 1024)
TIMINGS = ("median_ns", "p95_ns")


def validate(rows, mode, contracts):
    expected = {(workload, str(lanes)) for workload in WORKLOADS for lanes in LANES}
    if len(rows) != len(expected) or {(row["workload"], row["lanes"]) for row in rows} != expected:
        raise RuntimeError(f"Incorrect workload coverage for {mode}")
    for row in rows:
        key = row["workload"], row["lanes"]
        relevant = ("samples", "values_per_sample", "instructions", "checksum")
        contract = tuple(row[name] for name in relevant)
        if contract != contracts.setdefault(key, contract):
            raise RuntimeError(f"Workload or parity mismatch for {mode}/{key}")
        expects_simd = mode == "optimized" or (mode == "checked" and row["workload"] != "short_circuit")
        if row["simd_capable"] != str(int(expects_simd)):
            raise RuntimeError(f"Unexpected SIMD capability for {mode}/{key}")
        median, p95 = (float(row[timing]) for timing in TIMINGS)
        if not (math.isfinite(median) and math.isfinite(p95) and 0 < median <= p95):
            raise RuntimeError(f"Invalid timings for {mode}/{key}")


def collect(programs, trials, pause):
    rows = []
    contracts = {}
    for trial in range(trials):
        for mode in rotated_order(programs, trial):
            if rows:
                time.sleep(pause)
            results = list(csv.DictReader(io.StringIO(run(programs[mode]))))
            validate(results, mode, contracts)
            rows.extend(dict(trial=trial + 1, mode=mode, **row) for row in results)
        print(f"Trial {trial + 1}/{trials} complete", flush=True)
    return rows


def reduction(before, after):
    return round(100 * (before - after) / before, 2)


def summarize(rows, programs):
    for workload in WORKLOADS:
        for lanes in LANES:
            entry = dict(workload=workload, lanes=lanes)
            for mode in programs:
                group = [r for r in rows if r["workload"] == workload and int(r["lanes"]) == lanes and r["mode"] == mode]
                for timing in TIMINGS:
                    entry[f"{mode}_{timing}"] = round(statistics.median(float(row[timing]) for row in group), 4)
            before, after = entry["scalar_median_ns"], entry["checked_median_ns"]
            entry["checked_vs_scalar_pct"] = reduction(before, after)
            if "optimized" in programs:
                optimized = entry["optimized_median_ns"]
                entry["optimized_vs_checked_pct"] = reduction(after, optimized)
                entry["optimized_vs_scalar_pct"] = reduction(before, optimized)
            yield entry


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("scalar", type=Path)
    parser.add_argument("checked", type=Path)
    parser.add_argument("--optimized", type=Path)
    parser.add_argument("--trials", type=int, default=5)
    parser.add_argument("--pause", type=float, default=2.0)
    parser.add_argument("--cpu", type=int)
    parser.add_argument("--compiler", required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    if args.trials < 1 or not math.isfinite(args.pause) or args.pause < 0:
        parser.error("Use positive trials and a finite nonnegative pause")
    if args.cpu is not None:
        pin_to_cpu(args.cpu)
    programs = {"scalar": args.scalar, "checked": args.checked}
    if args.optimized:
        programs["optimized"] = args.optimized
    rows = collect(programs, args.trials, args.pause)
    write_csv(args.output, rows)
    write_csv(args.output.with_suffix(".summary.csv"), list(summarize(rows, programs)))
    settings = {
        "cpu": cpu_model(),
        "logical_cpu_affinity": args.cpu,
        "operating_system": platform.platform(),
        "compiler": args.compiler,
        "trials": args.trials,
        "pause_seconds": args.pause,
        "binaries": {name: str(exe.resolve()) for name, exe in programs.items()},
        "statistic": "medians of process medians and process nearest-rank P95 sample averages",
    }
    args.output.with_suffix(".host.json").write_text(json.dumps(settings, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
