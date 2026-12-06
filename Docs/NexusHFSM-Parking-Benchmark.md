# NexusHFSM parking benchmark

Measured on 2026-12-06 on an AMD Ryzen 9 9950X3D, Windows x64, with Clang 23.1.3 and Unreal Engine 5.7.4 Win64 Development.

## Standalone comparison

The [benchmark](../Tests/Standalone/HfsmParkingBenchmark.cpp) measures end-to-end scheduler cost in nanoseconds per agent offered to a sweep, including skipped agents. Each configuration ran in seven processes with interleaved, rotating order and affinity mask `1`. Each process measured 31 samples of 131,072 offered agents after setup. The table shows the median of process medians and the median of process P95s. Negative percentages mean lower latency. [Raw per-process results](Benchmarks/HfsmParking-2026-12-06.csv)

The workload has one active state and one small native task. Runnable agents tick every sweep. Parked-miss agents receive an unrelated event. Parked-wake agents receive a matching event on every 16th agent and park again after ticking. The one-agent wake case therefore wakes on every sweep. The benchmark checks callback totals before reporting.

| Agents | Workload | Original Step | Scalar Step | Scalar batch | Final forced scalar batch | Final auto batch | Auto vs. forced scalar | Auto vs. original |
| ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | Runnable | 10.374 / 11.153 | 10.429 / 10.989 | 13.366 / 14.110 | 13.488 / 14.199 | 13.560 / 14.148 | +0.5% | +30.7% |
| 1 | Parked, irrelevant event | 8.160 / 8.881 | 1.281 / 1.469 | 2.489 / 2.766 | 2.489 / 2.708 | 2.546 / 2.789 | +2.3% | -68.8% |
| 1 | Parked, wake | 10.303 / 10.918 | 12.227 / 12.753 | 15.121 / 15.794 | 15.086 / 15.783 | 15.231 / 16.061 | +1.0% | +47.8% |
| 1024 | Runnable | 10.406 / 10.989 | 10.581 / 11.415 | 11.034 / 11.644 | 11.088 / 11.779 | 11.098 / 11.759 | +0.1% | +6.7% |
| 1024 | Parked, irrelevant event | 8.309 / 8.782 | 1.305 / 1.425 | 0.287 / 0.288 | 0.287 / 0.307 | 0.137 / 0.137 | -52.3% | -98.4% |
| 1024 | Parked, wake | 8.954 / 9.469 | 1.981 / 2.266 | 1.160 / 1.309 | 1.153 / 1.190 | 0.971 / 1.189 | -15.8% | -89.2% |

The 1,024-agent parked-miss workload benefits first from skipping traversal in scalar `Step`, then from filtering contiguous scheduling data before dispatch. AVX2 reduces the cost of that batch path further. Sparse wakes leave real callback and cache-refresh work, so the incremental SIMD gain is smaller. Batches smaller than eight agents use scalar filtering. The all-runnable batch takes the `MustStep` fast path and skips event-mask filtering.

### Build variants

Compile `Tests/Standalone/HfsmParkingBenchmark.cpp` with the NexusHFSM runtime sources, excluding `NexusHFSMModule.cpp`, with C++20, `-O3 -DNDEBUG`, and `Source/NexusHFSM/Public` on the include path.

| Variant | Commit | Additional definitions |
| --- | --- | --- |
| Original Step | `c2a7aca` | None |
| Scalar Step | `4fa889e` | None |
| Scalar batch | `4fa889e` | `NEXUSHFSM_BENCH_BATCH` |
| Final forced scalar batch | `dcb8f4d` | `NEXUSHFSM_BENCH_BATCH`, `NEXUSHFSM_DISABLE_SIMD` |
| Final auto batch | `dcb8f4d` | `NEXUSHFSM_BENCH_BATCH` |

## Unreal automation benchmark

`NexusAI.Performance.HFSM` calls `Step` directly and measures the scalar early-out. These are separate editor runs, so the final column compares the scalar run to baseline. Each timing cell is median / P95 in nanoseconds per agent. Instance storage for this fixture increased from 138 to 154 bytes to cache parking state.

| Agents | Workload | Original | Scalar | Final | Scalar vs. original |
| ---: | --- | ---: | ---: | ---: | ---: |
| 1 | Runnable | 25.0 / 28.1 | 26.6 / 29.7 | 25.0 / 26.6 | +6.4% |
| 1000 | Runnable | 17.5 / 19.8 | 17.8 / 21.3 | 16.9 / 19.5 | +1.7% |
| 1 | Waiting | 15.6 / 15.6 | 1.6 / 3.1 | 1.6 / 3.1 | -89.7% |
| 1000 | Waiting | 15.4 / 21.5 | 1.5 / 2.2 | 1.5 / 1.7 | -90.3% |
| 1 | Transition-heavy | 37.5 / 40.6 | 39.1 / 43.7 | 32.8 / 32.8 | +4.3% |
| 1000 | Transition-heavy | 37.4 / 41.8 | 37.4 / 39.2 | 32.0 / 45.1 | 0.0% |

Editor and Game targets built. All eight HFSM tests, all nine GOAP tests, the performance group, and the standalone allocation probe passed. The probe observed zero post-setup allocations.
