# NexusHTN SIMD benchmark

Automatic dispatch uses AVX2 when at least 16 ranked guards remain to inspect and fit within the operation budget. Short domains use the original scalar search loop. Domains with a compound of at least four methods prepare packed masks for their ranked methods. Packed scalar handles smaller ranges and machines without AVX2 support.

## Performance gate

- Late matches in 16–128-method compounds improved by **27–76%** and complete rejection improved by **37–81%**. Automatic dispatch beat original scalar for median latency in all ten pairs at each of those widths. The 64-method sibling rollback case improved by **42%** and won all ten pairs. Forced AVX2 trailed packed scalar at widths four and eight on late matches and complete rejection. At width 16 it was faster on both, which supports the automatic threshold.
- SearchArea measured **49.8 / 59.0 ns** original and **49.3 / 58.4 ns** automatic. Median paired changes were **+1.5% / +3.6%**, within the independently measured scalar repeat variation of **8.2% / 38.0%**. In the first full run using the tuned executables, the paired changes were **+0.4% / −1.3%** with scalar variation of **5.8% / 15.5%**. The first implementation had a measurable SearchArea median regression of **5.2%** and added a width check at each choice. Moving dispatch outside the small-domain search loop resolved the gate failure in the two tuned runs.
- First-match wide cases added roughly **2 ns** to median latency at widths 16–128. Immediate primitive success added about **1.5 ns** by the medians across processes. These cases do little guard work and expose the cost of dispatch.
- The prepared domain object grew from **136 to 144 bytes**. Domains that pack guards also store a **56-byte** guard metadata object and **16 bytes per ranked method** of mask payload, excluding allocator overhead. SearchArea adds only the 8-byte pointer. Median preparation cost for the 128-method late-match fixture increased from **700 to 900 ns**. SearchArea preparation stayed at **300 ns**.

## Measurements

Measured on 2026-12-06 with an AMD Ryzen 9 9950X3D, Windows x64, and Clang 23.1.3. The four binaries used identical C++20 fixtures and `-O3 -DNDEBUG`. Original scalar was built from `dc8cccb`. Each trial rotated the four variants plus a repeat of the original binary. Processes ran below normal priority on logical CPU 0 with a one-second pause between them. The run saved each completed trial.

Each process measured 41 batches of 1,024 sequential plans after provisioning and warmup. Timing cells are the median across process medians and the median across process P95s in ns per plan. P95 refers to batch averages. Paired changes use the median of the ten within-trial ratios, so they can differ from ratios between the displayed medians. Scalar repeat variation is the nearest-rank P90 of absolute paired changes when running the original binary twice. Workspace peaks are agenda nodes, choices, steps, and trace entries. All variants returned identical counters.

| Workload | Original scalar | Packed scalar | Forced AVX2 | Automatic | Operations / backtracks | Workspace peaks |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Immediate | 10.3 / 11.2 | 11.5 / 13.3 | 11.8 / 14.4 | 11.8 / 13.2 | 1 / 0 | 1 / 0 / 1 / 0 |
| SearchArea | 49.8 / 59.0 | 49.1 / 58.4 | 48.9 / 58.8 | 49.3 / 58.4 | 15 / 1 | 8 / 3 / 5 / 3 |
| Deep | 116.7 / 131.2 | 117.0 / 134.1 | 115.8 / 127.8 | 115.8 / 126.3 | 31 / 0 | 16 / 15 / 1 / 15 |
| Rejected guards | 56.3 / 64.6 | 25.1 / 43.1 | 20.0 / 26.5 | 20.1 / 25.7 | 66 / 0 | 1 / 1 / 0 / 1 |
| Heavy backtracking | 4955.0 / 5041.9 | 4683.0 / 4789.1 | 4440.2 / 4512.1 | 4446.5 / 4544.0 | 1533 / 511 | 18 / 9 / 8 / 9 |
| Budget exhaustion | 811.2 / 863.0 | 774.6 / 818.1 | 743.8 / 778.7 | 746.7 / 787.5 | 256 / 78 | 18 / 9 / 8 / 9 |
| 16 methods, last match | 22.1 / 28.1 | 16.7 / 22.0 | 16.4 / 20.4 | 15.9 / 19.0 | 17 / 0 | 1 / 1 / 0 / 1 |
| 32 methods, last match | 33.1 / 41.3 | 20.1 / 30.8 | 17.5 / 20.1 | 17.6 / 20.3 | 33 / 0 | 1 / 1 / 0 / 1 |
| 64 methods, last match | 55.4 / 64.0 | 33.0 / 37.1 | 20.8 / 22.8 | 20.5 / 28.2 | 65 / 0 | 1 / 1 / 0 / 1 |
| 128 methods, last match | 102.6 / 113.2 | 46.2 / 60.8 | 24.9 / 34.0 | 24.9 / 30.9 | 129 / 0 | 1 / 1 / 0 / 1 |
| 128 methods, no match | 100.2 / 114.2 | 33.3 / 61.6 | 19.4 / 26.2 | 19.0 / 26.7 | 129 / 0 | 1 / 1 / 0 / 0 |
| 64 methods, rollback | 77.8 / 86.4 | 55.7 / 67.3 | 45.2 / 50.0 | 44.7 / 53.1 | 71 / 1 | 4 / 2 / 2 / 2 |
| 128 methods, first match | 13.9 / 16.0 | 14.3 / 14.3 | 15.6 / 21.2 | 15.8 / 20.1 | 2 / 0 | 1 / 1 / 0 / 1 |

[Per-trial results](Benchmarks/HtnSimd-2026-12-06.csv) · [Full timing summary](Benchmarks/HtnSimd-2026-12-06-summary.csv) · [PR chart](Benchmarks/HtnSimd-2026-12-06.png)

## Reproduce

Run from the NexusAI plugin root using PowerShell with Clang and Python. Use a fresh output directory.

```powershell
$Out = Join-Path $env:TEMP "NexusHTN-SIMD"
New-Item -ItemType Directory -Force $Out | Out-Null
git archive --format=zip --output "$Out/baseline.zip" dc8cccb Source/NexusHTN
Expand-Archive "$Out/baseline.zip" "$Out/baseline"

function Build-Runner($Module, $Name, $Definitions) {
    $Core = Get-ChildItem "$Module/Private/*.cpp" |
        Where-Object Name -ne 'NexusHTNModule.cpp' | ForEach-Object FullName
    $Tests = 'Source/NexusAITests/Private/Htn'
    & clang++ -std=c++20 -Wall -Wextra -Wpedantic -Werror -O3 -DNDEBUG @Definitions `
        "-I$Module/Public" "-I$Tests" @Core "$Tests/HtnBenchmarkWorkload.cpp" `
        Tests/Standalone/HtnSimdBenchmark.cpp -fuse-ld=lld -o "$Out/$Name.exe"
    if ($LASTEXITCODE) { throw "Build failed for $Name" }
}

Build-Runner "$Out/baseline/Source/NexusHTN" original @()
Build-Runner 'Source/NexusHTN' packed @('-DNEXUSHTN_GUARD_MODE=0')
Build-Runner 'Source/NexusHTN' avx2 @('-DNEXUSHTN_GUARD_MODE=1')
Build-Runner 'Source/NexusHTN' auto @('-DNEXUSHTN_GUARD_MODE=2')
python Tests/Standalone/RunHtnSimdBenchmark.py $Out --cpu 0 --trials 10 --pause 1 --output "$Out/results.csv"
```

The runner compares exact output across **7,720** parity cases before timing. These include guards near vector boundaries, true and false requirements, bit 63, priority ties, cutoffs inside vector groups, and rollback across siblings. The standalone allocation probe includes a wide scan and a budget cutoff inside it.

## Verification

The standalone reference interpreter matched 8,192 planning cases in each of packed scalar, forced AVX2, and automatic mode. All 26 public headers compiled as first includes. The allocation probe observed zero allocations after provisioning.

Both UE 5.7.4 Win64 Development targets built. Fresh reports passed for HTN (7), HFSM (8), GOAP (9), Utility (8), and the HTN benchmark (1). The separate Unreal consumer passed and imported the planner, domain, and workspace entry points from `UnrealEditor-NexusHTN.dll`.
