# Blackboard Int32 batch benchmark

`FBlackboardView::ReadInt32Batch` reads one resolved key from consecutive initialized boards. The single-board path validates the same layout, key, storage, and overlap rules, then reads the value directly. The pool-size check uses checked multiplication for typical batches and retains division when the multiplication could overflow. AVX2 still starts at 16 values. It reads the first two vectors directly and computes the loop bound once for the rest.

The standalone forced-scalar build defines `NEXUSBLACKBOARD_FORCE_SCALAR_BATCH` to compile out AVX2. Each benchmark binary checks its results against values read through the scalar per-board API.

## Results

Times are nanoseconds per returned value. Both gain columns use the original scalar median as the denominator. Previous and optimized builds were rerun in the same session.

| Boards | Original scalar median / P95 | Previous SIMD median / P95 | Optimized SIMD median / P95 | Previous gain | Optimized gain |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 3.6405 / 4.2225 | 3.9975 / 5.0280 | 2.4435 / 3.2940 | -9.81% | 32.88% |
| 16 | 0.4775 / 0.6645 | 0.4660 / 0.5645 | 0.4305 / 0.4520 | 2.41% | 9.84% |
| 25 | 0.3940 / 0.4205 | 0.3685 / 0.3970 | 0.3505 / 0.3660 | 6.47% | 11.04% |
| 100 | 0.2520 / 0.2525 | 0.2150 / 0.2215 | 0.2095 / 0.2100 | 14.68% | 16.87% |
| 1,000 | 0.3225 / 0.3370 | 0.2215 / 0.2240 | 0.2110 / 0.2280 | 31.32% | 34.57% |
| 10,000 | 0.4385 / 0.4670 | 0.2240 / 0.2880 | 0.2070 / 0.2125 | 48.92% | 52.79% |

Both optimized binaries execute the same scalar fast path for one board. The optimized forced-scalar binary measured 2.3540 ns at one board and the optimized dispatch binary measured 2.4435 ns. The optimized dispatch binary was 38.87% faster than the previous dispatch binary at one board, and 2.56% to 7.62% faster across the tested multi-board sizes.

The workload reads an Int32 key from 112-byte records on an AVX2-capable AMD Ryzen 9 9950X3D running Windows 11. Clang 23.1.3 built the executables for the Windows x64 MSVC target without global AVX2 options or LTO. Seven trial groups alternated the four executable variants in forward and reverse order, pinned to logical CPU 4 at below-normal priority and paused one second between processes. Each process warmed up once per batch size and took 41 samples, each covering about 200,000 values. The reported medians and P95s are medians of the respective process statistics.

## Reproduce

Run from the NexusAI plugin checkout using PowerShell with LLVM and Python on the path.

```powershell
$batchOut = Join-Path $env:TEMP 'NexusBlackboardBatchBenchmark'
New-Item -ItemType Directory -Force $batchOut | Out-Null
$batchRuntime = (Get-ChildItem Source/NexusBlackboard/Private -Filter '*.cpp' -Recurse |
    Where-Object Name -ne 'NexusBlackboardModule.cpp').FullName
$batchFlags = @(
    '-std=c++20', '-O3', '-DNDEBUG', '-Wall', '-Wextra', '-Wpedantic', '-Werror', '-fuse-ld=lld'
    '-ISource/NexusBlackboard/Public', '-ISource/NexusBlackboard/Private'
)
$batchSource = 'Tests/Standalone/BlackboardBatchBenchmark.cpp'
$batchScalar = Join-Path $batchOut 'scalar.exe'
$batchSimd = Join-Path $batchOut 'simd.exe'
clang++ @batchFlags -DNEXUSBLACKBOARD_FORCE_SCALAR_BATCH @batchRuntime $batchSource -o $batchScalar
if ($LASTEXITCODE -ne 0) { throw 'Scalar compilation failed' }
clang++ @batchFlags @batchRuntime $batchSource -o $batchSimd
if ($LASTEXITCODE -ne 0) { throw 'SIMD compilation failed' }
python -B Tests/Standalone/RunBlackboardBatchBenchmark.py $batchScalar $batchSimd --trials 7 --pause 2 --cpu 4 --output (Join-Path $batchOut 'batch.csv')
```
