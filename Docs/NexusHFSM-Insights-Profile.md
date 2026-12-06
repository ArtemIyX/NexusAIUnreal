# NexusHFSM Unreal Insights profile

Captured on 2026-12-06 using UE 5.7.4 Win64 Development Editor and an AMD Ryzen 9 9950X3D. `NexusAI.Insights.HFSM` passed in both capture builds. Timing data was exported by Unreal Insights from the GameThread and split by workload region.

## Findings

The coarse capture is the better comparison of named runtime stages. Values below are inclusive trace time in milliseconds, with shares relative to inclusive `Step` time. Workloads use 1,024 agents and 16 sweeps. The tasks have tiny native callbacks.

| Workload | Steps | Step total | Select transition | Tick path | Change path |
| --- | ---: | ---: | ---: | ---: | ---: |
| ParkedWake | 16,384 | 2.150 | 0.441 (20.5%) | 0.533 (24.8%) | — |
| Runnable | 16,384 | 2.230 | 0.469 (21.0%) | 0.590 (26.5%) | — |
| TransitionHeavy | 16,384 | 2.607 | 0.471 (18.1%) | 0.430 (16.5%) | 0.383 (14.7%) |
| Waiting | 16,384 | 0.370 | — | — | — |

- **Runnable agents.** Tick traversal was the largest named stage, followed closely by transition selection. The fixture has zero transitions, yet selection ran on every step. Cache whether the active path has any transitions and measure a bypass in the uninstrumented benchmark before attempting to optimize this path.
- **Transition-heavy agents.** The coarse timings for selection, ticking, and path changes were close. The detailed trace attributed 1.522 ms to path changes, including 0.327 ms to entry and 0.312 ms to exit. Path changes rose from 14.7% in the coarse trace to 36.8% with nested timers. Treat the detailed trace as a breakdown of the path, with its added instrumentation cost.
- **Parked irrelevant events.** All 16,384 steps hit the early-out. There were zero selection, tick, or path-change events in the region.
- **Wake and repark.** The detailed trace recorded 16,384 parked-mask collections totaling 0.307 ms, or 10.4% of traced step time. This is a candidate cost to isolate with the uninstrumented wake benchmark.
- **Sparse readiness batches.** The coarse scheduler-only region spent 29 µs in 1,024 readiness calls. The detailed trace observed 1,024 AVX2 calls and zero scalar dispatches for this 64-agent batch shape. Use the [standalone parking benchmark](NexusHFSM-Parking-Benchmark.md) for SIMD speed comparisons.

The workload regions deliberately isolate runtime overhead. Real task and guard callbacks, deeper graphs, and concurrent agent work can change the ranking. Each scope adds overhead relative to the tens-of-nanoseconds uninstrumented steps. Use counts and coarse relative shares for diagnosis, and the standalone benchmark for absolute latency. The Insights log contained engine memory-tag and session-region warnings. The five HFSM regions exported at each level, with the expected step and batch counts.

## Capture and export

Set `NEXUSHFSM_INSIGHTS=1` for coarse scopes or `2` for detail before UBT. Re-evaluate the module rules with `-NoUBTMakefiles`. The default is `0`, and Shipping forces `0`. Standalone builds use the default and include no Unreal trace headers. The level-0 Editor DLL contained none of the checked CPU timer strings. Both level-0 UE targets built, all eight HFSM and nine GOAP tests passed, and the HFSM benchmark and standalone allocation probe passed.

Run the Editor with these arguments in addition to the project path.

```text
-ExecCmds="Automation RunTests NexusAI.Insights.HFSM"
-TestExit="Automation Test Queue Empty"
-trace=cpu,region
-tracefile=<output>/level-1.utrace
-unattended -nop4 -NullRHI -nosound
```

Open the trace in Unreal Insights, or export the same timer tables with these arguments.

```text
-OpenTraceFile=<output>/level-1.utrace -AutoQuit -NoUI
-ExecOnAnalysisCompleteCmd="TimingInsights.ExportTimerStatistics <output>/level-1-{region}.csv -threads=GameThread -timers=NexusHFSM_* -region=NexusHFSM_*"
```

Local trace and CSV artifacts are under `NexusAIExample/Saved/Automation/HFSM-Insights-1796563271783-final`. The trace files are `level-1.utrace` and `level-2.utrace`.
