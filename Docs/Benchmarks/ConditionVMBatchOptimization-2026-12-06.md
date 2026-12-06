# Condition VM batch optimization benchmark

Measured on 2026-12-06. The comparison uses the original optimized AVX2 batch evaluator at `9cc6a37` and the evaluator with all ten optimizations at `d33d044`. Both builds use `NEXUSCONDITIONVM_BATCH_MODE=2` and the same public `EvaluateBatch` workloads.

## Results

Times are nanoseconds per returned lane. The change columns report latency reductions using `100 × (before − after) / before`. Positive values are faster and negative values are slower.

| Workload | Lanes | Median before | Median after | Median change | P95 before | P95 after | P95 change |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Literal Bool | 1 | 14.632 | 14.873 | -1.65% | 20.740 | 20.972 | -1.12% |
| Literal Bool | 8 | 1.891 | 2.884 | -52.54% | 2.292 | 3.308 | -44.34% |
| Literal Bool | 65 | 1.804 | 1.073 | +40.52% | 2.207 | 1.116 | +49.45% |
| Literal Bool | 1,024 | 1.393 | 0.847 | +39.21% | 1.552 | 0.882 | +43.16% |
| Blackboard Bool | 1 | 68.187 | 67.261 | +1.36% | 77.345 | 76.772 | +0.74% |
| Blackboard Bool | 8 | 8.691 | 8.533 | +1.83% | 14.830 | 13.638 | +8.04% |
| Blackboard Bool | 65 | 9.223 | 6.236 | +32.38% | 15.397 | 9.113 | +40.81% |
| Blackboard Bool | 1,024 | 8.327 | 5.295 | +36.41% | 12.648 | 6.924 | +45.25% |
| Blackboard Float32 | 1 | 36.301 | 37.250 | -2.61% | 43.947 | 45.653 | -3.88% |
| Blackboard Float32 | 8 | 5.820 | 7.106 | -22.10% | 8.247 | 11.209 | -35.91% |
| Blackboard Float32 | 65 | 5.926 | 3.616 | +38.99% | 11.425 | 5.276 | +53.82% |
| Blackboard Float32 | 1,024 | 5.391 | 3.061 | +43.22% | 8.182 | 4.541 | +44.50% |
| Short circuit | 1 | 15.523 | 15.900 | -2.43% | 21.318 | 23.645 | -10.92% |
| Short circuit | 8 | 20.599 | 6.651 | +67.71% | 26.454 | 11.528 | +56.42% |
| Short circuit | 65 | 19.678 | 6.612 | +66.40% | 25.943 | 9.109 | +64.89% |
| Short circuit | 1,024 | 19.379 | 6.296 | +67.51% | 25.725 | 9.103 | +64.61% |

- At 65 and 1,024 lanes, median latency dropped **32.38% to 67.51%** across the four workloads.
- Short-circuit median latency dropped **66.40% to 67.71%** at all three batch widths. The earlier evaluator used scalar execution for this workload.
- At eight lanes, Literal Bool took **52.54% longer** and Blackboard Float32 took **22.10% longer**. Blackboard Bool improved **1.83%**.
- At one lane, median latency ranged from **1.36% faster** to **2.61% slower**. The short-circuit P95 increased **10.92%**.

## Method

- AMD Ryzen 9 9950X3D, Windows 11 build 26300, pinned to logical CPU 4. CPUID and XCR0 confirmed AVX2 and AVX-512F availability.
- Both revisions were built with Clang 23.1.3, C++20, `-O3 -DNDEBUG`, warnings as errors, precise floating point, no automatic vectorization or LTO, and lld. Insights was disabled.
- Seven paired process trials used the existing runner’s rotating order and a one-second pause between executions. Each process warmed up each case, then took 31 timed samples. The table reports the median of the process medians and the median of the process P95 values.
- Each timed sample passed scalar parity checks. All 16 cases matched across revisions on instruction counts, sample sizes, and output checksums.

The suite measures the standard batch API. The prepared-column and dense-output APIs, fault replay, and the four-lane tail path require dedicated cases for individual performance measurements.

Build the [standalone benchmark](../../Tests/Standalone/ConditionVMBatchBenchmark.md#reproduce) from each revision with mode 2. For the paired run, use `collect` from `RunConditionVMBatchBenchmark.py` with the baseline under the `checked` eligibility label and the current build under `optimized`. Those labels select the expected branch eligibility for parity validation. Both executables are built in mode 2.

[Full-precision results and checksums](ConditionVMBatchOptimization-2026-12-06.csv)

## Eight-lane regression fix

The optimized batch evaluator now folds verified Boolean expressions built only from Boolean and integer literals, comparisons, and logic during preparation. Standard batch evaluation can then publish the result directly. The AVX2 backend validates all eight raw Float32 loads together in a vector register after checking the board bindings. Non-finite lanes still receive their original scalar diagnostics.

The rerun compiled the worktree fix on top of `d33d044` and compared it with `9cc6a37` (original optimized AVX2) and `d33d044` (before the fix). It used the same compiler, flags, CPU affinity, workloads, and seven-trial protocol above. All workloads passed scalar parity and all three binaries produced identical checksums for every case.

| Workload | Lanes | AVX2 baseline ns | Before fix ns | After fix ns | Before fix vs. baseline | After fix vs. baseline | After vs. before fix |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Literal Bool | 1 | 14.255 | 14.764 | 2.716 | -3.57% | +80.95% | +81.60% |
| Literal Bool | 8 | 1.885 | 2.769 | 0.882 | -46.96% | +53.20% | +68.15% |
| Literal Bool | 65 | 1.818 | 1.071 | 0.376 | +41.06% | +79.34% | +64.95% |
| Literal Bool | 1,024 | 1.385 | 0.844 | 0.311 | +39.10% | +77.53% | +63.11% |
| Blackboard Bool | 1 | 66.837 | 66.971 | 66.461 | -0.20% | +0.56% | +0.76% |
| Blackboard Bool | 8 | 8.659 | 8.693 | 6.882 | -0.39% | +20.53% | +20.84% |
| Blackboard Bool | 65 | 9.234 | 6.247 | 6.253 | +32.35% | +32.28% | -0.10% |
| Blackboard Bool | 1,024 | 8.324 | 5.296 | 5.306 | +36.37% | +36.26% | -0.17% |
| Blackboard Float32 | 1 | 36.594 | 36.838 | 34.846 | -0.67% | +4.77% | +5.41% |
| Blackboard Float32 | 8 | 5.733 | 7.069 | 5.415 | -23.32% | +5.54% | +23.40% |
| Blackboard Float32 | 65 | 5.904 | 3.640 | 3.634 | +38.34% | +38.44% | +0.17% |
| Blackboard Float32 | 1,024 | 5.389 | 3.052 | 3.070 | +43.37% | +43.03% | -0.60% |
| Short circuit | 1 | 15.213 | 15.771 | 15.810 | -3.67% | -3.92% | -0.24% |
| Short circuit | 8 | 20.331 | 6.677 | 6.616 | +67.16% | +67.46% | +0.91% |
| Short circuit | 65 | 19.573 | 6.606 | 6.580 | +66.25% | +66.38% | +0.39% |
| Short circuit | 1,024 | 19.203 | 6.261 | 6.148 | +67.40% | +67.99% | +1.80% |

Median times are nanoseconds per returned lane. The three percentage columns report latency reductions, with positive values indicating lower latency.

- At eight lanes, Literal Bool fell from **2.770 to 0.882 ns per lane** and Blackboard Float32 fell from **7.069 to 5.415 ns per lane**. They are **53.20%** and **5.54%** faster than the original AVX2 baseline.
- At 65 and 1,024 lanes, every workload remains **32.28% to 79.34%** faster than the original baseline. Against the previous optimized build, the three nonliteral workloads changed by **0.60% slower to 1.80% faster** at those widths.

[Full-precision median and P95 comparison](ConditionVMBatchEightLane-2026-12-06.csv)
