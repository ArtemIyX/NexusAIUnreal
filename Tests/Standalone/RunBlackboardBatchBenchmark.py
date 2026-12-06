"""Compare forced-scalar and SIMD-dispatched builds of the same Blackboard batch benchmark."""

import argparse
import csv
import io
import math
from pathlib import Path
import statistics
import time

from RunBlackboardBenchmark import cpu_model
from RunHtnSimdBenchmark import pin_to_cpu, run, write_csv


BOARD_COUNTS = (1, 16, 25, 100, 1000, 10000)


def collect(programs, trials, pause):
    results = []
    contracts = {}
    for trial in range(trials):
        for mode, executable in (programs if trial % 2 == 0 else reversed(programs)):
            if results:
                time.sleep(pause)
            rows = list(csv.DictReader(io.StringIO(run(executable))))
            if tuple(int(row["boards"]) for row in rows) != BOARD_COUNTS:
                raise RuntimeError(f"Unexpected board counts in {mode} run")
            for row in rows:
                median = float(row["median_ns"])
                p95 = float(row["p95_ns"])
                if not (math.isfinite(median) and math.isfinite(p95) and 0 < median <= p95):
                    raise RuntimeError(f"Invalid timings in {mode} run")
                contract = tuple(row[name] for name in ("stride_bytes", "samples", "values_per_sample"))
                if contract != contracts.setdefault(row["boards"], contract):
                    raise RuntimeError(f"Mismatched benchmark parameters for {row['boards']} boards")
                results.append(dict(trial=trial + 1, mode=mode, **row))
    return results


def summarize(rows):
    for count in BOARD_COUNTS:
        by_mode = {
            mode: [row for row in rows if row["mode"] == mode and int(row["boards"]) == count]
            for mode in ("scalar", "simd")
        }
        before, after = (
            statistics.median(float(row["median_ns"]) for row in samples)
            for samples in by_mode.values()
        )
        before_p95, after_p95 = (
            statistics.median(float(row["p95_ns"]) for row in samples)
            for samples in by_mode.values()
        )
        yield dict(
            boards=count,
            scalar_median_ns=round(before, 4),
            simd_median_ns=round(after, 4),
            scalar_p95_ns=round(before_p95, 4),
            simd_p95_ns=round(after_p95, 4),
            latency_reduction_pct=round(100 * (before - after) / before, 2),
        )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("scalar", type=Path)
    parser.add_argument("simd", type=Path)
    parser.add_argument("--trials", type=int, default=7)
    parser.add_argument("--pause", type=float, default=2)
    parser.add_argument("--cpu", type=int)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    if args.trials < 1 or not math.isfinite(args.pause) or args.pause < 0:
        parser.error("Use positive trials and a finite nonnegative pause")
    if args.cpu is not None:
        pin_to_cpu(args.cpu)
    print(f"{cpu_model()}, logical CPU {args.cpu}, {args.trials} trial pairs, {args.pause:g}s between processes", flush=True)
    rows = collect((("scalar", args.scalar), ("simd", args.simd)), args.trials, args.pause)
    write_csv(args.output, rows)
    write_csv(args.output.with_suffix(".summary.csv"), list(summarize(rows)))


if __name__ == "__main__":
    main()
