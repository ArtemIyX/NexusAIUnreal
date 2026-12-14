# NexusBlackboard storage and access benchmark

Measured on AMD Ryzen 9 9950X3D, Windows 11 build 26300, with Clang 23.1.3 targeting `x86_64-pc-windows-msvc`. The standalone executable used C++20, `-O3 -DNDEBUG`, and lld with no link-time optimization. The separate Unreal verification used UE 5.7.4 Win64 Development for game, editor, and external Editor consumer.

The schema contains 16 Int32, 8 Float32, and 8 Boolean keys. Its board stride and default block are each 112 bytes. Prepared layout metadata is 2,151 logical bytes, counting the layout object, key records, lookup IDs, and name bytes with terminators. This estimate includes names stored inline and excludes allocator overhead, spare capacity, and the separately reported default block.

## Measurements

Times are nanoseconds per operation, shown as median / P95.

| Workload | 1 board | 100 boards | 1,000 boards |
| --- | ---: | ---: | ---: |
| Initialize | 2.572 / 2.708 | 2.699 / 2.739 | 2.388 / 2.562 |
| Sequential resolved read | 2.632 / 2.681 | 2.501 / 2.611 | 2.462 / 2.504 |
| Sequential direct read | 0.940 / 0.953 | 0.800 / 0.818 | 0.762 / 0.789 |
| Mixed resolved read and write | 2.810 / 2.874 | 2.840 / 2.908 | 2.826 / 2.894 |
| Mixed direct read and write | 0.841 / 0.880 | 0.771 / 0.786 | 0.753 / 0.763 |

| Layout workload | Median / P95 |
| --- | ---: |
| Prepare and seal one layout | 1,525.000 / 1,590.625 |
| Resolve one typed key by name | 16.024 / 17.149 |

The runner used three serial processes pinned to logical CPU 4 at below-normal Windows priority and paused two seconds between processes. Each process took 41 samples per workload. A sample covers 32 layouts for preparation, 120,000 operations for initialization, lookup, or sequential reading, or 240,000 operations for mixed access. A mixed visit performs one dependent read and write. The table takes the median of each process-level median and the median of each process-level nearest-rank P95.

The hot loops time the same Int32 slot across equivalent pools. The direct baseline uses separately compiled byte copies after validating the type, size, offset, and writer. Each timed pair starts from matching bytes and alternates execution order. Untimed checks compare the checksums and the complete pools. The access differences include checked-call status handling and the cost of validating resolved handles. The measurements cover this schema, workload and host.

## Reproduce

Run from the NexusAI plugin checkout using PowerShell with LLVM and Python on the path.

```powershell
$benchOut = Join-Path $env:TEMP 'NexusBlackboardBenchmark'
New-Item -ItemType Directory -Force $benchOut | Out-Null
$benchRuntime = (Get-ChildItem Source/NexusBlackboard/Private -Filter '*.cpp' -Recurse |
    Where-Object Name -ne 'NexusBlackboardModule.cpp').FullName
$benchSources = @(
    'Tests/Standalone/BlackboardBenchmark.cpp'
    'Tests/Standalone/BlackboardBenchmarkWorkloads.cpp'
    'Tests/Standalone/BlackboardBenchmarkBaseline.cpp'
)
$benchExe = Join-Path $benchOut 'BlackboardBenchmark.exe'
clang++ -std=c++20 -O3 -DNDEBUG -Wall -Wextra -Wpedantic -Werror -fuse-ld=lld `
    -ISource/NexusBlackboard/Public -ISource/NexusBlackboard/Private `
    @benchRuntime @benchSources -o $benchExe
if ($LASTEXITCODE -ne 0) { throw 'Benchmark compilation failed' }
python -B Tests/Standalone/RunBlackboardBenchmark.py $benchExe `
    --trials 3 --pause 2 --cpu 4 `
    --compiler 'Clang 23.1.3 x86_64-pc-windows-msvc, C++20 -O3 -DNDEBUG, lld, no LTO' `
    --unreal-configuration 'UE 5.7.4 Win64 Development game, editor and external editor' `
    --output (Join-Path $benchOut 'blackboard-benchmark.csv')
```

The runner writes per-process results, a summary CSV, and host settings JSON.
