# Condition VM batch benchmark

Measured on AMD Ryzen 9 9950X3D, Windows 11 build 26300, with Clang 23.1.3 targeting Windows x64 MSVC. Builds used C++20 with warnings treated as errors, `-O3 -DNDEBUG`, strict floating-point options, and lld. Automatic loop and SLP vectorization were disabled in all three binaries. Modes 1 and 2 use explicitly targeted AVX2. The benchmark runs the same batch API and data in all modes with Insights disabled.

| Mode | Implementation |
| --- | --- |
| 0 | Force the original scalar evaluator for every lane |
| 1 | Eight-lane AVX2 with per-lane checked Blackboard reads |
| 2 | Eight-lane AVX2 with packet-validated read-only Blackboard bases and cached byte offsets |

Branching programs, short tails, absent AVX2, and failed packets use the existing scalar evaluator. Each lane publishes its own diagnostic. Failed lanes retain their prior value.

## Uninstrumented results

Median nanoseconds per returned lane. The three percentage columns report latency reductions using `100 × (before − after) / before`. A negative value means longer latency.

| Workload | Lanes | Scalar | Checked AVX2 | Optimized AVX2 | SIMD vs. scalar | Hotspot optimization vs. checked | Optimized vs. scalar |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Literal Bool | 1 | 14.3631 | 14.3845 | 14.4989 | -0.15% | -0.80% | -0.95% |
| Literal Bool | 8 | 12.5290 | 2.3773 | 1.9150 | 81.03% | 19.45% | 84.72% |
| Literal Bool | 65 | 11.4179 | 2.2604 | 1.8025 | 80.20% | 20.26% | 84.21% |
| Literal Bool | 1,024 | 11.3770 | 1.8143 | 1.3885 | 84.05% | 23.47% | 87.80% |
| Blackboard Bool | 1 | 64.4119 | 65.2527 | 67.5476 | -1.31% | -3.52% | -4.87% |
| Blackboard Bool | 8 | 65.3519 | 28.0869 | 8.6670 | 57.02% | 69.14% | 86.74% |
| Blackboard Bool | 65 | 63.1746 | 28.6157 | 9.1712 | 54.70% | 67.95% | 85.48% |
| Blackboard Bool | 1,024 | 62.3184 | 26.8845 | 8.2962 | 56.86% | 69.14% | 86.69% |
| Blackboard Float32 | 1 | 36.4944 | 36.0580 | 33.6853 | 1.20% | 6.58% | 7.70% |
| Blackboard Float32 | 8 | 34.7336 | 14.0747 | 5.8289 | 59.48% | 58.59% | 83.22% |
| Blackboard Float32 | 65 | 34.5192 | 13.5027 | 5.8868 | 60.88% | 56.40% | 82.95% |
| Blackboard Float32 | 1,024 | 34.2148 | 13.1226 | 5.3955 | 61.65% | 58.88% | 84.23% |
| Short circuit | 1 | 15.0940 | 15.1306 | 15.1672 | -0.24% | -0.24% | -0.48% |
| Short circuit | 8 | 20.1294 | 20.1019 | 19.5221 | 0.14% | 2.88% | 3.02% |
| Short circuit | 65 | 19.4734 | 19.2140 | 18.8019 | 1.33% | 2.14% | 3.45% |
| Short circuit | 1,024 | 19.2383 | 19.0109 | 18.5242 | 1.18% | 2.56% | 3.71% |

Seven trials rotated process order and used one second between processes, logical CPU 4 affinity, and below-normal child priority on Windows. Each process took 31 samples targeting about 65,536 returned lanes per sample. The CSVs preserve per-process medians and nearest-rank P95 sample averages. Results were verified bitwise against the existing typed scalar API, and checksums, instruction counts, and workloads matched across binaries. The scalar fallback rows reflect run variation and dispatch overhead. The literal-only program performs no Blackboard reads.

## Unreal Insights hotspot

Two UE 5.7.4 Win64 Development Editor trace builds ran the same instrumented Blackboard Bool workload, 256 sweeps of 1,024 agents. Both captures had 32,768 SIMD packets and 229,376 staging calls. Inclusive time is in milliseconds.

| Scope | Events | Checked | Optimized | Reduction |
| --- | ---: | ---: | ---: | ---: |
| Batch | 256 | 24.742 | 13.496 | 45.45% |
| Packet preflight | 32,768 | 1.059 | 0.816 | 22.95% |
| Vector packet | 32,768 | 22.153 | 11.233 | 49.29% |
| Blackboard staging | 229,376 | 14.061 | 5.007 | 64.39% |

Blackboard staging accounted for 56.8% of the checked batch region. The checked backend repeated key and view validation for every lane at every load. The optimized backend validates the exact layout and full board stride once per packet, then reads each value at its verified byte offset with unaligned-safe value copies. It retains canonical Bool and finite Float32 checks and replays faults through scalar evaluation. The nested trace scopes add overhead and are used for attribution. Use the uninstrumented comparison for end-to-end latency.

## Reproduce

Run from the NexusAI plugin checkout using PowerShell with LLVM and Python on the path.

```powershell
$batchOut = Join-Path $env:TEMP 'NexusConditionVMBatchBenchmark'
New-Item -ItemType Directory -Force $batchOut | Out-Null
$batchRoots = @('Source/NexusConditionVM/Private', 'Source/NexusBlackboard/Private')
$batchRuntime = (Get-ChildItem -Path $batchRoots -Filter '*.cpp' -Recurse |
    Where-Object Name -NotLike '*Module.cpp').FullName
$batchSources = @(
    'Source/NexusAITests/Private/ConditionVM/ConditionBatchFixture.cpp'
    'Tests/Standalone/ConditionVMBatchBenchmark.cpp'
)
$batchFlags = @(
    '-std=c++20', '-O3', '-DNDEBUG', '-Wall', '-Wextra', '-Wpedantic', '-Werror'
    '-fno-fast-math', '-ffp-contract=off', '-fno-vectorize', '-fno-slp-vectorize', '-fuse-ld=lld'
    '-ISource/NexusConditionVM/Public', '-ISource/NexusConditionVM/Private', '-ISource/NexusRuntimeSupport/Public'
    '-ISource/NexusBlackboard/Public', '-ISource/NexusBlackboard/Private'
    '-ISource/NexusAITests/Private/ConditionVM'
)
$batchNames = @('scalar', 'checked', 'optimized')
foreach ($batchMode in 0..2) {
    $batchExe = Join-Path $batchOut ($batchNames[$batchMode] + '.exe')
    clang++ @batchFlags "-DNEXUSCONDITIONVM_BATCH_MODE=$batchMode" @batchRuntime @batchSources -o $batchExe
    if ($LASTEXITCODE -ne 0) { throw "Batch compilation failed for mode $batchMode" }
}
python -B Tests/Standalone/RunConditionVMBatchBenchmark.py `
    (Join-Path $batchOut 'scalar.exe') (Join-Path $batchOut 'checked.exe') `
    --optimized (Join-Path $batchOut 'optimized.exe') --trials 7 --pause 1 --cpu 4 `
    --compiler 'Clang 23.1.3, C++20, precise FP, no auto-vectorization or LTO' `
    --output (Join-Path $batchOut 'comparison.csv')
```

For trace capture, set `NEXUSCONDITIONVM_BATCH_MODE=1` or `2` and `NEXUSCONDITIONVM_INSIGHTS=2` before rebuilding the Editor with `-NoUBTMakefiles`. Run `NexusAI.Insights.ConditionVMBatch` with `-trace=cpu,region` and `-tracefile=<output>.utrace`. Export GameThread metrics with an Insights response file containing the following command and pass its path as `-ExecOnAnalysisCompleteCmd=@=<file.rsp>` with `-OpenTraceFile`, `-NoUI`, and `-AutoQuit`.

```text
TimingInsights.ExportTimerStatistics <output-{region}.csv> -threads=GameThread -timers=NexusConditionVM_* -region=NexusConditionVM_BlackboardBool
```

[Unreal Insights CSV export reference](https://dev.epicgames.com/community/learning/knowledge-base/lwx6/unreal-engine-unreal-insights-automated-trace-analysis-and-csv-export)
