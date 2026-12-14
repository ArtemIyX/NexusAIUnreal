"""Run one Blackboard benchmark process at a time and verify workload parity."""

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

from RunHtnSimdBenchmark import pin_to_cpu, run, write_csv


def cpu_model():
    if os.name == "nt":
        import winreg

        key = r"HARDWARE\DESCRIPTION\System\CentralProcessor\0"
        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, key) as handle:
            return winreg.QueryValueEx(handle, "ProcessorNameString")[0].strip()
    return platform.processor() or platform.machine()


def collect(executable, trials, pause):
    expected = {("prepare", "0"), ("resolve_name", "0")}
    expected.update(
        (workload, boards)
        for boards in ("1", "100", "1000")
        for workload in ("initialize", "read_checked", "read_direct", "mixed_checked", "mixed_direct")
    )
    reference = {}
    results = []
    for trial in range(1, trials + 1):
        if trial != 1:
            time.sleep(pause)
        rows = list(csv.DictReader(io.StringIO(run(executable))))
        if len(rows) != len(expected) or {(row["workload"], row["boards"]) for row in rows} != expected:
            raise RuntimeError(f"Trial {trial} did not emit every expected benchmark row")
        for row in rows:
            key = row["workload"], row["boards"]
            contract = {name: value for name, value in row.items() if name not in ("median_ns", "p95_ns")}
            if contract != reference.setdefault(key, contract):
                raise RuntimeError(f"Trial {trial} changed checksum or workload details for {key}")
            median = float(row["median_ns"])
            p95 = float(row["p95_ns"])
            if not (math.isfinite(median) and math.isfinite(p95) and 0 < median <= p95):
                raise RuntimeError(f"Trial {trial} emitted invalid timings for {key}")
            results.append(dict(trial=trial, **row))
        print(f"Trial {trial}/{trials} complete", flush=True)
    return results


def summarize(rows):
    by_workload = {}
    for row in rows:
        key = row["workload"], row["boards"]
        by_workload.setdefault(key, []).append(row)
    summary = []
    for group in by_workload.values():
        entry = {key: value for key, value in group[0].items() if key != "trial"}
        for field in ("median_ns", "p95_ns"):
            entry[field] = f"{statistics.median(float(row[field]) for row in group):.3f}"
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
        "summary": "median of per-process median and nearest-rank P95",
    }
    args.output.with_suffix(".host.json").write_text(json.dumps(settings, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
