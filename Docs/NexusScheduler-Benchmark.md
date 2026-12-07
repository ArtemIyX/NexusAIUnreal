# NexusScheduler standalone benchmark

The harness measures `FScheduler::PlanTick` latency over 96 logical ticks per trial. Each workload uses 128, 1,024, and 5,000 requests per tick. The fixed workload seed drives owner IDs, slice assignments, priorities, and estimated costs.

| Workload | Input history |
| --- | --- |
| `sparse_periodic` | Long slice periods stagger work across ticks with spare budget. |
| `mixed_saturation` | Explicit events span all four work classes and compete for global and slice budgets. |
| `interrupt_bursts` | Every eighth tick, every third request becomes an emergency event and bypasses periodic cadence. |
| `backlog_aging` | Tight budgets defer optional events. A preparation pass carries each deferred ID and its first-eligible timestamp into later ticks. |
| `degradation_recovery` | Host pressure raises the level twice, allows two 30-tick recovery streaks, then reenters overload. The input includes protected periodic work. |

Setup, the preparation pass, and output buffer allocation happen before measurements. Each of seven trials starts with fresh scheduler state and replays the same history. Timing covers one planning call at a time, including scheduler-owned scratch work. The harness checks counts and folds the checksum after each timed interval.

The CSV contains one row per workload and size. `ticks` is the history length per trial. `admitted`, `deferred`, and `waiting` are per-trial totals. Deferred counts include policy and budget deferrals and protected shortfalls. Waiting counts cover cadence. The median and nearest-rank P95 use planning times from all seven trials, in microseconds per tick. The checksum folds decision IDs, dispositions, run ordinals, backlog timestamps, global and per-slice budget use, and applied and next levels. A workload fails if counts or the checksum differ across trials.

## Compile when authorized

From the plugin checkout, use PowerShell with C++20 `clang++` and `lld` available. Each executable links only the portable scheduler sources.

```powershell
$schedulerSources = (Get-ChildItem Source/NexusScheduler/Private/Scheduler -Filter '*.cpp').FullName
$schedulerBenchmark = Join-Path $env:TEMP 'NexusSchedulerBenchmark.exe'
$schedulerReference = Join-Path $env:TEMP 'NexusSchedulerReference.exe'

clang++ -std=c++20 -O2 -DNDEBUG -fno-vectorize -fno-slp-vectorize -fuse-ld=lld `
    -ISource/NexusScheduler/Public @schedulerSources `
    Tests/Standalone/SchedulerBenchmark.cpp Tests/Standalone/SchedulerBenchmarkInputs.cpp `
    Tests/Standalone/SchedulerBenchmarkOptions.cpp `
    -o $schedulerBenchmark
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

clang++ -std=c++20 -fuse-ld=lld -ISource/NexusScheduler/Public @schedulerSources `
    Tests/Standalone/SchedulerReferenceTest.cpp Tests/Standalone/SchedulerReferenceModel.cpp `
    Tests/Standalone/SchedulerBackendBoundaryTest.cpp Tests/Standalone/SchedulerBenchmarkOptions.cpp `
    -o $schedulerReference
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
```

## Run when authorized

The reference executable exits with failure and reports the seed, scenario, and tick of the first mismatch. Record CPU, OS, compiler, and flags alongside any benchmark CSV.

```powershell
& $schedulerReference
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$schedulerCsv = Join-Path $env:TEMP 'NexusSchedulerBenchmark.csv'
& $schedulerBenchmark | Set-Content -Encoding utf8 $schedulerCsv
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
```

## Scalar baseline results

For the expanded backend comparison and gate sweep, see [SIMD and scalar fast-path results](NexusScheduler-Optimization-Benchmark.md). The current harness includes additional state in its checksum, so compare checksum values within a single harness version.
