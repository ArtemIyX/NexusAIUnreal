# NexusHFSM transition-free path benchmark

Measured on 2026-12-06 with an AMD Ryzen 9 9950X3D on Windows x64. Baseline `7cf01b3`, change `2ec3786`. Both revisions used tracing off. Lower latency is better.

Program preparation records whether each state or any ancestor has outgoing transitions. A path change copies the resolved leaf's flag to the instance. `Step` skips selection when the flag is clear. Task ticks, completion bookkeeping, and event parking still follow the normal paths.

## UE 5.7.4 Win64 Development

`NEXUSHFSM_INSIGHTS=0` for both builds. `NexusAI.Performance.HFSM` measured 41 samples of 64 sweeps per workload. Timing cells are median / P95 in nanoseconds per agent. Percentage changes compare medians.

| Workload | Agents | Before | After | Median change |
| --- | ---: | ---: | ---: | ---: |
| Runnable | 1 | 26.6 / 28.1 | 15.6 / 17.2 | -41.4% |
| Runnable | 1000 | 19.1 / 27.7 | 10.9 / 13.3 | -42.9% |
| Waiting | 1 | 1.6 / 3.1 | 1.6 / 3.1 | 0.0% |
| Waiting | 1000 | 1.5 / 2.0 | 1.5 / 2.4 | 0.0% |
| Transition-heavy | 1 | 39.1 / 40.6 | 35.9 / 37.5 | -8.2% |
| Transition-heavy | 1000 | 37.9 / 43.5 | 38.3 / 46.4 | +1.1% |

The waiting case already exits before transition selection. The transition-heavy case continues selecting transitions, and its 1,000-agent median rose 1.1% in these separate editor runs. The benchmark fixture remained **154 bytes per instance**.

## Paired standalone runs

The [standalone parking benchmark](../Tests/Standalone/HfsmParkingBenchmark.cpp) ran with Clang 23.1.3, `-std=c++20 -O3 -DNDEBUG`, and affinity mask `1`. Eight trials rotated the order of the four binaries. Each process measured 31 samples of 131,072 offered agents. Each cell gives the median of process medians and the median of process P95s, in nanoseconds per offered agent. The batch variants use automatic readiness filtering. In the 1,024-agent wake case, one agent in 16 receives a matching event. [Raw results](Benchmarks/HfsmNoTransition-2026-12-06.csv)

| Workload | Agents | Step before | Step after | Step median change | Batch before | Batch after | Batch median change |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Runnable | 1 | 10.731 / 11.374 | 6.909 / 7.342 | -35.6% | 13.620 / 14.382 | 10.242 / 10.725 | -24.8% |
| Parked, irrelevant event | 1 | 1.470 / 1.721 | 1.276 / 1.519 | -13.2% | 2.543 / 2.781 | 2.542 / 2.790 | -0.1% |
| Parked, wake | 1 | 12.295 / 13.023 | 8.619 / 9.128 | -29.9% | 15.301 / 16.019 | 12.056 / 12.559 | -21.2% |
| Runnable | 1024 | 10.631 / 11.412 | 7.296 / 7.671 | -31.4% | 11.134 / 11.750 | 7.901 / 8.393 | -29.0% |
| Parked, irrelevant event | 1024 | 1.309 / 1.553 | 1.304 / 1.401 | -0.4% | 0.137 / 0.171 | 0.136 / 0.137 | -0.7% |
| Parked, wake | 1024 | 1.968 / 2.304 | 1.812 / 2.080 | -8.0% | 0.970 / 1.031 | 0.810 / 0.903 | -16.4% |

Runnable agents showed the largest consistent gain. Wake-heavy paths benefited when they entered normal `Step` processing. Parked-miss results are a control because that path already bypasses selection.

Both UE targets built. All eight HFSM and nine GOAP tests, the UE benchmark, and the standalone allocation probe passed. HFSM retained zero post-setup allocations in the probe.
