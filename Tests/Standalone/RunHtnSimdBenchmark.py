"""Compare separately built HTN binaries while keeping one plan in flight."""

import argparse
import csv
import ctypes
import io
import math
import os
from pathlib import Path
import statistics
import subprocess
import time


TIMING_FIELDS = (
    "prepare_median_ns", "prepare_p95_ns", "plan_median_ns", "plan_p95_ns",
)
NON_PARITY_FIELDS = {"workload", "domain_size", *TIMING_FIELDS}


def pin_to_cpu(cpu):
    if cpu < 0:
        raise ValueError("CPU index must be nonnegative")
    if os.name == "nt":
        kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel.GetCurrentProcess.restype = ctypes.c_void_p
        kernel.SetProcessAffinityMask.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
        kernel.SetProcessAffinityMask.restype = ctypes.c_int
        if not kernel.SetProcessAffinityMask(kernel.GetCurrentProcess(), 1 << cpu):
            raise ctypes.WinError(ctypes.get_last_error())
    else:
        os.sched_setaffinity(0, {cpu})


def run(executable, *args):
    flags = subprocess.BELOW_NORMAL_PRIORITY_CLASS if os.name == "nt" else 0
    return subprocess.check_output([str(executable.resolve()), *args], text=True, creationflags=flags)


def print_parity(original, variants, pause):
    reference = run(original, "--parity")
    for name, executable in variants.items():
        time.sleep(pause)
        if run(executable, "--parity") != reference:
            raise RuntimeError(f"Exact parity failed for {name}")
    print(f"{len(reference.splitlines())} parity cases matched across all variants", flush=True)


def rotated_order(variants, trial):
    names = list(variants)
    rotation = trial % len(names)
    order = names[rotation:] + names[:rotation]
    if trial // len(names) % 2:
        order.reverse()
    return order


def collect(variants, trials, pause, output):
    results = []
    contracts = {}
    workloads = None
    for trial in range(trials):
        for position, variant in enumerate(rotated_order(variants, trial)):
            time.sleep(pause)
            rows = list(csv.DictReader(io.StringIO(run(variants[variant]))))
            current = [row["workload"] for row in rows]
            if not current or len(set(current)) != len(current):
                raise RuntimeError(f"No valid workload list from {variant}")
            if workloads is None:
                workloads = current
            if current != workloads:
                raise RuntimeError(f"Workload names or order changed for {variant}")
            for row in rows:
                workload = row["workload"]
                contract = {key: value for key, value in row.items() if key not in NON_PARITY_FIELDS}
                if contract != contracts.setdefault(workload, contract):
                    raise RuntimeError(f"Result and counters differ for {variant} on {workload}")
                results.append(dict(trial=trial + 1, position=position + 1, variant=variant, **row))
        write_csv(output, results)
        print(f"Trial {trial + 1}/{trials} complete", flush=True)
    return results


def write_csv(path, rows):
    with path.open("w", newline="", encoding="utf-8") as file:
        writer = csv.DictWriter(file, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)


def summarize(rows, variants):
    trials = {}
    by_workload = {}
    for row in rows:
        trials[row["trial"], row["variant"], row["workload"]] = row
        by_workload.setdefault(row["workload"], set()).add(row["trial"])

    summary = []
    for workload, numbers in by_workload.items():
        baselines = [trials[number, "original", workload] for number in sorted(numbers)]
        for variant in variants:
            current = [trials[number, variant, workload] for number in sorted(numbers)]
            entry = dict(workload=workload, variant=variant)
            for key in TIMING_FIELDS:
                entry[key] = round(statistics.median(float(row[key]) for row in current), 4)
            for key in ("plan_median_ns", "plan_p95_ns"):
                changes = [(float(row[key]) / float(base[key]) - 1) * 100
                           for row, base in zip(current, baselines, strict=True)]
                field = key.removesuffix("_ns")
                entry[f"{field}_delta_pct"] = round(statistics.median(changes), 3)
                entry[f"{field}_wins"] = sum(change < 0 for change in changes)
                if variant == "original-repeat":
                    index = math.ceil(0.90 * len(changes)) - 1
                    entry[f"{field}_aa_noise_pct"] = round(sorted(map(abs, changes))[index], 3)
                else:
                    entry[f"{field}_aa_noise_pct"] = ""
            summary.append(entry)
    return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary_directory", type=Path)
    parser.add_argument("--trials", type=int, default=10)
    parser.add_argument("--candidate", action="store_true", help="compare original.exe and candidate.exe")
    parser.add_argument("--pause", type=float, default=1.0, help="seconds between child processes")
    parser.add_argument("--cpu", type=int, default=0)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    if args.trials < 2:
        parser.error("--trials must be at least two for a paired comparison")
    names = ("original", "candidate") if args.candidate else ("original", "packed", "avx2", "auto")
    variants = {name: args.binary_directory / f"{name}.exe" for name in names}
    if not math.isfinite(args.pause) or args.pause < 0:
        parser.error("--pause must be a finite nonnegative duration")
    pin_to_cpu(args.cpu)
    print_parity(variants["original"], {name: path for name, path in variants.items() if name != "original"}, args.pause)
    variants = {"original": variants["original"], "original-repeat": variants["original"], **variants}
    rows = collect(variants, args.trials, args.pause, args.output)
    summary = summarize(rows, variants)
    write_csv(args.output.with_name(args.output.stem + "-summary.csv"), summary)


if __name__ == "__main__":
    main()
