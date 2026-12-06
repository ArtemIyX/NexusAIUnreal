# NexusHTN planning benchmark

Measured on 2026-12-06 on an AMD Ryzen 9 9950X3D, Windows x64, with Unreal Engine 5.7.4 Win64 Development, MSVC 14.51.36263, and Windows SDK 10.0.26100.0.

## Results

Preparation uses 41 single-call samples of `Prepare` on a fresh domain, including validation, table copies, and method ranking. Planning uses 41 samples after a warmup. Each sample times 1,024 sequential calls on a prepared domain and pre-provisioned workspace, then divides elapsed time by 1,024. Planning P95 is the nearest-rank P95 of those batch averages. Timing is in nanoseconds per call.

Table sizes are primitives, compounds, methods, and subtasks. A search operation is one task dispatch or one method inspection, including a rejected guard. A backtrack is one selected method undone. Peak counts are occupied agenda nodes, choices, tentative orders, and method-trace entries. The agenda peak includes retained nodes whose dispatch has already occurred. The workspace capacities are 64, 32, 32, and 32 entries respectively.

| Workload | Table sizes | Prepare median / P95 (ns) | Plan median / P95 (ns) | Operations | Backtracks | Workspace peaks |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Immediate | 1 / 0 / 0 / 0 | 100.0 / 100.0 | 13.4 / 15.2 | 1 | 0 | 1 / 0 / 1 / 0 |
| SearchArea | 7 / 3 / 6 / 9 | 300.0 / 400.0 | 54.9 / 68.9 | 15 | 1 | 8 / 3 / 5 / 3 |
| Deep | 1 / 15 / 15 / 15 | 400.0 / 600.0 | 135.2 / 156.0 | 31 | 0 | 16 / 15 / 1 / 15 |
| Rejected guards | 0 / 1 / 65 / 0 | 600.0 / 800.0 | 57.9 / 76.2 | 66 | 0 | 1 / 1 / 0 / 1 |
| Heavy backtracking | 2 / 2 / 3 / 10 | 300.0 / 500.0 | 5,320.6 / 6,054.9 | 1,533 | 511 | 18 / 9 / 8 / 9 |
| Budget exhaustion | 2 / 2 / 3 / 10 | 300.0 / 500.0 | 892.1 / 1,169.8 | 256 | 78 | 18 / 9 / 8 / 9 |

SearchArea combines check-in, access and survey alternatives, and reporting. It returns five orders after rolling back a failed reservation path. Its P95 batch average is 0.069 µs against the roadmap's 50 µs typical squad planning target. Deep uses the maximum depth of 16. Rejected guards inspects 64 inapplicable methods before an empty method wins. Heavy backtracking exhausts all 256 combinations of eight binary compound choices followed by an unsatisfied primitive. Budget exhaustion uses the same domain with the default 256-operation cap. These fixtures measure the synchronous planner in isolation.

## Unreal verification

Both `NexusAIExampleEditor` and `NexusAIExample` built for Win64 Development. Exported reports passed for HTN (7), HFSM (8), GOAP (9), Utility (8), and the HTN benchmark (1). The HTN suite includes SearchArea reservation rollback, rollback across a later sibling, ordering, scratch and output bounds, and the test-owned HFSM integration.

Set `$Engine` to the Unreal installation and `$Project` to the example project's absolute `.uproject` path. Use a fresh `$Reports` folder for the exports.

```powershell
$Build = "$Engine/Engine/Build/BatchFiles/Build.bat"
$Editor = "$Engine/Engine/Binaries/Win64/UnrealEditor-Cmd.exe"
foreach ($Target in 'NexusAIExampleEditor', 'NexusAIExample') {
    & $Build $Target Win64 Development "-Project=$Project" -WaitMutex -NoHotReloadFromIDE -NoUBTMakefiles
}
foreach ($Suite in 'NexusAI.HTN', 'NexusAI.HFSM', 'NexusAI.GOAP', 'NexusAI.Utility', 'NexusAI.Performance.HTN') {
    & $Editor $Project "-ExecCmds=Automation RunTests $Suite" '-TestExit=Automation Test Queue Empty' `
        "-ReportExportPath=$Reports/$Suite" -unattended -nop4 -NullRHI -nosound -NoSplash
}
```

For the separate DLL check, install the [consumer plugin](../Tests/UnrealConsumer/NexusHtnConsumer.uplugin) and NexusAI in an otherwise empty C++ UE 5.7 host project. Enable the consumer in the host descriptor and build the host's Win64 Development Editor target with the build command above. Run `NexusAI.External.HTNDll` with that host and the same automation switches. The test passed in `NexusHtnHostEditor`. Its consumer DLL imported `Prepare`, `IsValidTask`, `Plan`, and the domain and workspace constructors and destructors from `UnrealEditor-NexusHTN.dll`.

```powershell
llvm-readobj --coff-imports "$HostRoot/Plugins/NexusHtnConsumer/Binaries/Win64/UnrealEditor-NexusHtnConsumer.dll"
```

## Standalone verification

Clang 23.1.3 compiled and linked the standalone consumers in C++20 with warnings treated as errors. All 26 public headers compiled as first includes. The reference interpreter matched the planner for 512 generated acyclic domains and all 16 initial fact masks in each domain. The calibrated allocation probe observed zero post-provisioning allocations across a successful plan with rollback, no plan, operation and depth exhaustion, workspace exhaustion, insufficient output, invalid request, and workspace reuse.

Run from the NexusAI plugin root.

```powershell
$Sources = Get-ChildItem Source/NexusHTN/Private/*.cpp |
    Where-Object Name -ne 'NexusHTNModule.cpp' | ForEach-Object FullName
foreach ($Test in 'HtnReferenceTest', 'HtnAllocationTest') {
    & clang++ -std=c++20 -Wall -Wextra -Wpedantic -Werror -O3 -DNDEBUG -ISource/NexusHTN/Public `
        @Sources "Tests/Standalone/$Test.cpp" -fuse-ld=lld -o "$env:TEMP/$Test.exe"
    & "$env:TEMP/$Test.exe"
}
```
