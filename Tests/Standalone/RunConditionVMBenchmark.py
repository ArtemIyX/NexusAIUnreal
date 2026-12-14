"""Collect paced Condition VM benchmark trials and check workload parity."""

import argparse
import csv
import io
import json
import math
import os
from pathlib import Path
import platform
import statistics
import time

from RunBlackboardBenchmark import cpu_model
from RunHtnSimdBenchmark import pin_to_cpu, run, write_csv


WORKLOAD_STEPS = {
    "literal_bool": (6, 6),
    "boards_bool": (6, 6),
    "boards_float": (7, 7),
    "short_circuit_taken": (8, 4),
    "short_circuit_untaken": (8, 7),
}
MODES = ("prepare", "direct", "vm", "traced")
TIMINGS = ("median_ns", "p95_ns")


def validate(rows):
    by_key = {(row["workload"], row["mode"]): row for row in rows}
    expected = {(workload, mode) for workload in WORKLOAD_STEPS for mode in MODES}
    if len(rows) != len(expected) or set(by_key) != expected:
        raise RuntimeError("The benchmark did not emit every expected workload and mode")
    for workload, (decoded, executed) in WORKLOAD_STEPS.items():
        direct = by_key[workload, "direct"]
        for mode in MODES:
            row = by_key[workload, mode]
            steps = executed if mode in ("vm", "traced") else 0
            capacity = int(row["trace_capacity"])
            if int(row["decoded_steps"]) != decoded or int(row["executed_steps"]) != steps:
                raise RuntimeError(f"Unexpected instruction counts in {workload}/{mode}")
            if (mode == "traced" and capacity < steps) or (mode != "traced" and capacity != 0):
                raise RuntimeError(f"Unexpected trace capacity in {workload}/{mode}")
            if mode != "prepare" and row["checksum"] != direct["checksum"]:
                raise RuntimeError(f"VM/direct result checksum differs for {workload}/{mode}")
            median, p95 = (float(row[field]) for field in TIMINGS)
            if not (math.isfinite(median) and math.isfinite(p95) and 0 < median <= p95):
                raise RuntimeError(f"Invalid timings for {workload}/{mode}")


def collect(executable, trials, pause):
    reference = {}
    collected = []
    for trial in range(1, trials + 1):
        if trial != 1:
            time.sleep(pause)
        rows = list(csv.DictReader(io.StringIO(run(executable))))
        validate(rows)
        for row in rows:
            key = row["workload"], row["mode"]
            contract = {name: value for name, value in row.items() if name not in TIMINGS}
            if contract != reference.setdefault(key, contract):
                raise RuntimeError(f"Trial {trial} changed the workload or result at {key}")
            collected.append(dict(trial=trial, **row))
        print(f"Trial {trial}/{trials} complete", flush=True)
    return collected


def summarize(rows):
    by_key = {}
    for row in rows:
        by_key.setdefault((row["workload"], row["mode"]), []).append(row)
    summary = []
    for equivalent in by_key.values():
        entry = {key: value for key, value in equivalent[0].items() if key != "trial"}
        for field in TIMINGS:
            entry[field] = f"{statistics.median(float(row[field]) for row in equivalent):.3f}"
        summary.append(entry)
    return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("--trials", type=int, default=3)
    parser.add_argument("--pause", type=float, default=2.0, help="seconds between child processes")
    parser.add_argument("--cpu", type=int, help="optional logical CPU affinity")
    parser.add_argument("--compiler", required=True, help="compiler version and build options")
    parser.add_argument("--unreal-configuration", required=True, help="separately verified Unreal configuration")
    parser.add_argument("--output", type=Path, required=True, help="per-process CSV path")
    args = parser.parse_args()
    if args.trials < 1:
        parser.error("--trials must be positive")
    if not math.isfinite(args.pause) or args.pause < 0:
        parser.error("--pause must be finite and nonnegative")
    if args.cpu is not None:
        pin_to_cpu(args.cpu)

    rows = collect(args.executable, args.trials, args.pause)
    write_csv(args.output, rows)
    write_csv(args.output.with_suffix(".summary.csv"), summarize(rows))
    settings = {
        "cpu": cpu_model(),
        "logical_cpu_affinity": args.cpu,
        "operating_system": platform.platform(),
        "compiler": args.compiler,
        "unreal_configuration": args.unreal_configuration,
        "benchmark_binary": str(args.executable.resolve()),
        "process_trials": args.trials,
        "seconds_between_processes": args.pause,
        "initial_pause_seconds": 0,
        "windows_child_priority": "below normal" if os.name == "nt" else None,
        "floating_point": "binary32 round-to-nearest/even, masked exceptions, gradual underflow",
        "summary": "median of per-process median and nearest-rank P95 sample means",
    }
    args.output.with_suffix(".host.json").write_text(json.dumps(settings, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
