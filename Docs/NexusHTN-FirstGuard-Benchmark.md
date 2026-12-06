# NexusHTN first-guard experiment

The current AVX2 implementation at `6e233f9` remains the runtime default. The scalar first-guard shortcut improved early matches, but both versions failed the regression gate. The experiment found a small gain on one part of method selection. The Insights profile still identifies choice and expansion as the dominant stage when many branches fail.

## Candidates

1. **Scalar prefix.** For ranges already eligible for AVX2, check the first ranked guard with scalar code and return rank zero on a match. On a miss, use the existing vector kernel. The logical operation count charges the first guard once even when the kernel compares that lane again.
2. **Scalar prefix with pointer forwarding.** Pass the two guard-mask pointers already loaded by the scalar check, along with count and facts, directly to the vector kernel. This reduced the late-match median penalty of the first implementation. Both candidates preserve the scalar fallback and the existing AVX2 threshold.

The first candidate improved the 16–128-method early cases by **3.9–6.6%**. Late-match median increased **4.2%** at 16 methods and **3.7%** at 32 methods. It won one of twelve and zero of twelve pairs respectively on those late cases.

The pointer-forwarding candidate improved early matches by **3.6–6.5%** in its first run and **3.8–6.6%** on confirmation. Median latency on late and absent cases stayed near baseline or improved. The P95 increase on wide misses recurred. The 64-method absent case rose **8.1%** then **15.5%**, with three and one P95 wins respectively. The 128-method absent case rose **16.5%** then **13.5%**. In the confirmation run, the 64-method absent and 128-method late P95 increases exceeded the measured scalar repeat variation. SearchArea stayed within measured variation in all runs.

## Pointer-forwarding confirmation

Changes are medians of paired ratios against current AVX2. Positive values indicate more time. The repeat band is the P90 of absolute P95 differences between two runs of the baseline binary.

| Workload | Median change | P95 change | P95 wins | P95 repeat band |
| --- | ---: | ---: | ---: | ---: |
| SearchArea | +0.0% | -1.1% | 7/12 | 17.918% |
| 16 methods, first | -6.6% | -10.2% | 12/12 | 23.276% |
| 32 methods, first | -6.3% | -13.2% | 12/12 | 25.896% |
| 64 methods, first | -3.8% | -12.9% | 11/12 | 16.327% |
| 128 methods, first | -4.8% | -12.6% | 10/12 | 11.062% |
| 16 methods, last | +2.3% | +0.0% | 6/12 | 16.558% |
| 32 methods, last | +2.0% | +2.2% | 5/12 | 31.696% |
| 64 methods, last | -3.3% | +3.9% | 2/12 | 22.436% |
| 128 methods, last | -1.9% | +16.2% | 2/12 | 14.783% |
| 16 methods, absent | -2.4% | +2.6% | 5/12 | 46.923% |
| 32 methods, absent | -2.5% | -1.1% | 6/12 | 34.272% |
| 64 methods, absent | -5.1% | +15.5% | 1/12 | 7.24% |
| 128 methods, absent | -0.5% | +13.5% | 2/12 | 21.769% |
| 64 methods, rollback | -3.7% | +3.9% | 4/12 | 13.202% |

## Method and reproduction

Measured on 2026-12-06 on an AMD Ryzen 9 9950X3D, Windows x64, with Clang 23.1.3, C++20 and `-O3 -DNDEBUG`. Each campaign rotated current AVX2, a repeat of that same executable, and one candidate through 12 paired trials. Processes ran below normal priority on logical CPU 0. Pauses between processes were 1.5 seconds for the first two campaigns and two seconds for confirmation. Each sample averages 1,024 sequential plans. Each process measured 41 batches per workload after warmup.

The exact output comparison matched **7,720 cases** in each campaign, including ordered method traces, rollback, and budgets ending inside a vector group. Every timing workload matched baseline result and resource counters. Widths four and eight exercise the packed scalar control.

Use the standalone build commands in [the SIMD benchmark](NexusHTN-SIMD-Benchmark.md). Build `original.exe` with the module at `6e233f9`. Build `candidate.exe` using either patch from the PR evidence archive applied to that same module revision. Use the same `HtnSimdBenchmark.cpp` fixture and default automatic guard mode for both.

```powershell
python Tests/Standalone/RunHtnSimdBenchmark.py $Out --candidate --cpu 0 --trials 12 --pause 2 --output "$Out/confirmation.csv"
```

The archive `NexusHTN-AI-4-FirstGuard-20261206.zip` contains both patches, per-trial measurements and summaries for all three campaigns. It is saved in the example project's `Saved/PR-Artifacts` folder for the future PR.
