# AI-12 Exception-free Nexus runtime

Nexus runtime code handles recoverable allocation failures through explicit status returns. The shared RuntimeSupport module selects Unreal diagnostics in engine builds and C++ assertions in standalone builds. Configuration and input validation runs with diagnostics enabled or disabled.

## Recovery verified

| Path | Allocation failure behavior |
|---|---|
| Foliage cook and decode | Return capacity status and preserve the caller's previous output. |
| Foliage snapshot and provider preparation | Preserve the active publication and the ownership of admitted queries. The optional direct cell index uses the sorted lookup when its allocation fails. |
| Vision and transmittance composition | Keep the prior prepared state and retain the established allocation and capacity statuses. |
| Attention profile and listener | Keep the prior profile and listener state. Existing listeners retain the profile they prepared against. |
| Hearing | Keep the previous prepared categories and their handles. |
| StimulusBus and burst coalescer | Keep the previous bus and producer state and permit a successful retry. |

Portable tests inject failure at each observed preparation allocation in the five migrated modules. They verify the returned status and the affected prior state or fallback. Allocation probes cover both conventional C++ allocation and the shared fallible allocator. The Unreal WorldAdapter test injects a runtime allocation failure across the NexusAI and Foliage module boundary and verifies that the active revision continues to serve queries.

## Build and regression results

| Verification | Result |
|---|---|
| Portable Visual Studio 2026 x64 Debug and Release CTest | 30 passed in each configuration. RuntimeSupport 1, Foliage 5, Vision 5, Attention 6, Hearing 7, StimulusBus 6. |
| Portable clang++ with `-fno-exceptions` | ConditionVM and Reservations reference suites passed. |
| UE 5.7 Win64 Development Editor | Built and passed all 53 scoped automation tests. No failures or warnings. |
| UE 5.7 Win64 Shipping | Built. The shipping compile responses confirm `_HAS_EXCEPTIONS=0` and `PLATFORM_EXCEPTIONS_DISABLED=1` for RuntimeSupport and all five migrated modules. UE 5.7 enables exceptions in its default Editor compile environment. |
| Source audit | Zero explicit C++ `try`, `catch`, `throw`, or Unreal module exception opt-ins in `Source/`. ConditionVM, GOAP, and Reservations use the shared diagnostics for existing invariants. |
| Binary parity | Cooked fixture, unique-origin replay, composed replay, and AI-11 solid-only replay all matched byte for byte. |

Configure each suite with `cmake -S Tests/Standalone/<suite> -B <build> -G "Visual Studio 18 2026" -A x64`. Then run `cmake --build <build> --config <Debug-or-Release>` and `ctest --test-dir <build> -C <Debug-or-Release> --output-on-failure --no-tests=error`. The portable build helper disables exceptions on production targets.

For Unreal, use `Build.bat NexusAIExampleEditor Win64 Development` and `Build.bat NexusAIExample Win64 Shipping` with the project path. The Editor used `Automation RunTests NexusAI.Foliage+NexusAI.Vision+NexusAI.Attention+NexusAI.Hearing+NexusAI.StimulusBus+NexusAI.ConditionVM+NexusAI.GOAP+NexusAI.Reservations` with `-NullRHI` and `-notrace`.

Local logs, build scripts, automation results, replays, and benchmark CSVs are in `%TEMP%/NexusAI-NoExceptions`. Cooked binary comparison and its deterministic fixture are in `%TEMP%/NexusFoliage-Cook-Parity-AI12`. Both 576-byte fixture files have SHA-256 `4abb3f03697b3798368cf9307b81d0c27b34c6c68d98bb2f1ca77db41381a614`.

## Post-migration foliage benchmark

Seven portable Release runs of the existing 300-frame workload recorded zero tracked allocations after preparation across all 11 scenarios. Times are grid provider times. P99 is the median of the seven run P99s, and worst is the highest frame across all seven runs.

| Workload | P99 | Worst frame |
|---|---:|---:|
| Dense | 0.407 ms | 0.468 ms |
| 100 near / 500 far | 0.428 ms | 0.615 ms |
| 100 near / 500 far, unique origins | 0.931 ms | 1.006 ms |

## Static review

The reviewer found that aligned allocation needed to validate the alignment and store its allocation header without typed pointer arithmetic. The allocator now validates the alignment and copies the header as bytes. Allocation counters and failure injection share one runtime implementation across Unreal modules, with bookkeeping compiled out in Shipping. The reviewer rechecked those changes, the candidate-before-publication paths, and retention of foliage snapshot leases.

## C++ caller updates

Foliage C++ callers use `FFoliageCookedBytes` for encoded output and `FFoliageSnapshotHandle` for snapshots. `FFoliageCookedData` owns move-only fallible buffers. Populate those buffers with explicit fallible operations such as `TryAssign`. The cooked file format and the solid-ray and transmittance provider interfaces retain their existing contracts.

## Commits

| Commit | Scope |
|---|---|
| `6db79e2` | Shared fallible ownership, prepared buffers, diagnostics, and allocation failure test support. |
| `8b46754` | ConditionVM, GOAP, and Reservations diagnostic migration. |
| `35df42b` | Attention, Hearing, and StimulusBus preparation and fault tests. |
| `e0a51ec` | Foliage and Vision preparation, cooking, publication, and Unreal integration. |
