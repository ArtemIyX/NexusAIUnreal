# NexusReservations benchmark

The standalone harness reports median and nearest-rank P95 latency, throughput, estimated provisioned storage, publication retries, contention failures, and scratch usage. It uses synthetic resources and simulated ticks. UE and gameplay components stay outside the measured workload.

## Workloads

| Workload | What one timed unit measures |
| --- | --- |
| Uncontended claim, renew, query, release | One operation across 256 capacity-one resources, measured in separate groups |
| Hot shared resource | One claim attempt and the release of a successful claim, with 2, 4, or 8 workers sharing one capacity-one resource |
| Mixed capacities | The same worker operation across 32 shared resources with capacities 1, 2, 4, and 8 |
| Reconciliation | One `EndWorkerPhase` call after workers have joined |
| Dense and sparse expiry | One tick boundary with 2,048 or one due lease, respectively |
| Owner invalidation | One tick boundary invalidating 1,024 owners with live leases |
| Large tick jump | One boundary jumping 4,096 ticks with 2,048 due leases |

Each row uses 31 samples. Thread creation, table provisioning, and test-data setup are outside the timed regions. Worker measurements include opening the start latch and waiting for worker completion. Each worker makes 128 claim attempts per sample. Retry and rejection counters are summed across samples. Scratch high-water records the largest worker sample.

## Build and run when authorized

From the plugin checkout, use an optimized standalone C++20 build. Gather the reservation sources recursively and omit the Unreal module bootstrap.

```powershell
$reservationSources = (Get-ChildItem Source/NexusReservations/Private -Recurse -Filter '*.cpp' |
    Where-Object Name -NotLike '*Module.cpp').FullName
$reservationHarness = @(
    'Tests/Standalone/ReservationBenchmark.cpp'
    'Tests/Standalone/ReservationBenchmarkWorkers.cpp'
)
$reservationBench = Join-Path $env:TEMP 'NexusReservationsBenchmark.exe'
clang++ -std=c++20 -O3 -DNDEBUG -Wall -Wextra -Wpedantic -Werror -fuse-ld=lld `
    -ISource/NexusReservations/Public -ISource/NexusReservations/Private -ISource/NexusRuntimeSupport/Public `
    @reservationSources @reservationHarness -o $reservationBench
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $reservationBench | Set-Content -Encoding utf8 'NexusReservationsBenchmark.csv'
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
```

Record CPU, OS, compiler, flags, and worker counts with the CSV. Use worker results and reconciliation results together when evaluating the end-to-end phase cost.

## Results

Benchmark execution is deferred. Uncontended operation and expiry targets remain unmeasured. [Reservation budgets](Reference/01-core-runtime/reservations-and-leases.md#budgets)
