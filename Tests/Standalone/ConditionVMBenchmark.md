# NexusConditionVM scalar benchmark

Measured on AMD Ryzen 9 9950X3D, Windows 11 build 26300, with Clang 23.1.3 targeting `x86_64-pc-windows-msvc`. The standalone executable used C++20 with warnings treated as errors, `-O3 -DNDEBUG`, strict floating-point options, and lld. Loop and SLP vectorization were disabled. The benchmark links the portable runtime sources and uses separate translation units for direct C++ and the VM without LTO.

## Measurements

Times are nanoseconds per preparation or evaluation, shown as median / P95. Steps show the number of VM instructions executed and decoded. Prepared bytes count the program object and its instruction vector capacity.

| Workload | Steps | Prepared bytes | Prepare | Direct C++ | VM | Traced VM |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Literal Bool | 6/6 | 368 | 121.875 / 125.000 | 1.117 / 1.127 | 14.763 / 15.270 | 27.640 / 28.307 |
| Agent/Squad Bool | 6/6 | 608 | 168.750 / 184.375 | 4.243 / 4.480 | 19.263 / 19.750 | 36.943 / 37.363 |
| Agent/Squad Float32 | 7/7 | 648 | 181.250 / 184.375 | 7.450 / 7.727 | 28.313 / 29.220 | 53.797 / 54.207 |
| Short circuit, branch taken | 4/8 | 888 | 190.625 / 206.250 | 0.933 / 1.307 | 10.413 / 10.630 | 21.907 / 22.410 |
| Short circuit, branch untaken | 7/8 | 888 | 193.750 / 196.875 | 7.663 / 7.973 | 22.890 / 23.343 | 39.423 / 40.467 |

The runner launched three serial processes pinned to logical CPU 4 at below-normal Windows priority and paused two seconds between processes. Each process took 41 samples per workload. A sample covers 32 program preparations or 30,000 evaluations. The table shows medians of the respective process medians and nearest-rank P95 sample averages.

Preparation starts with the fixture layouts already sealed. Direct C++ reads the same checked Blackboard keys and honors the same short-circuit semantics. Each workload checks result bits, status, trace length, and producer bytes before sampling. The measured execution modes rotate through direct, ordinary, and traced evaluation, with checksum parity checked after samples. Traced runs use 16 caller-owned entries and exclude display or export work.

The verified floating-point environment is IEEE binary32 round-to-nearest/even with masked exceptions and gradual underflow. Untraced VM medians spanned 10.413–28.313 ns. The Agent/Squad Float32 and untaken-branch cases fall within the roadmap's 20–80 ns range for representative programs. The other cases were below that band. This measures individual programs on the stated host.

## Reproduce

Run from the NexusAI plugin checkout using PowerShell with LLVM and Python on the path.

```powershell
$conditionOut = Join-Path $env:TEMP 'NexusConditionVMBenchmark'
New-Item -ItemType Directory -Force $conditionOut | Out-Null
$conditionRoots = @('Source/NexusConditionVM/Private', 'Source/NexusBlackboard/Private')
$conditionRuntime = (Get-ChildItem -Path $conditionRoots -Filter '*.cpp' -Recurse |
    Where-Object Name -NotLike '*Module.cpp').FullName
$conditionBenchmark = (Get-ChildItem -Path Tests/Standalone -Filter 'ConditionVMBenchmark*.cpp').FullName
$conditionFlags = @(
    '-std=c++20', '-O3', '-DNDEBUG', '-Wall', '-Wextra', '-Wpedantic', '-Werror'
    '-fno-fast-math', '-ffp-contract=off', '-fno-vectorize', '-fno-slp-vectorize', '-fuse-ld=lld'
    '-ISource/NexusConditionVM/Public', '-ISource/NexusConditionVM/Private', '-ISource/NexusRuntimeSupport/Public'
    '-ISource/NexusBlackboard/Public', '-ISource/NexusBlackboard/Private'
)
$conditionExe = Join-Path $conditionOut 'ConditionVMBenchmark.exe'
clang++ @conditionFlags @conditionRuntime @conditionBenchmark -o $conditionExe
if ($LASTEXITCODE -ne 0) { throw 'Condition VM benchmark compilation failed' }
python -B Tests/Standalone/RunConditionVMBenchmark.py $conditionExe `
    --trials 3 --pause 2 --cpu 4 `
    --compiler 'Clang 23.1.3 x86_64-pc-windows-msvc, C++20 -O3 -DNDEBUG, strict FP, vectorization disabled, lld, no LTO' `
    --unreal-configuration 'UE 5.7.4 Win64 Development game and editor' `
    --output (Join-Path $conditionOut 'condition-vm-benchmark.csv')
```

The runner writes per-process results, a summary CSV, and host settings JSON.
