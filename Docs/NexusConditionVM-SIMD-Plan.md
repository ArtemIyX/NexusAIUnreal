# Condition VM SIMD implementation plan

## Objective

Evaluate one prepared Condition VM program across a batch of agents. Measure the same request through the scalar evaluator, the first SIMD backend, and the optimized backend. Keep the existing single-evaluation, trace, bytecode, and Blackboard layout contracts.

## 1. Add a checked batch entry point

- Accept a span of existing evaluation contexts and a caller-owned span of typed lane results. Report insufficient output capacity before evaluation. Keep excess output entries untouched. Each lane publishes its own diagnostic and preserves its prior value on failure.
- Preserve exact Blackboard layout preflight, IEEE binary32 behavior, diagnostic order, and result bits. Keep the path allocation-free and engine-free in standalone builds.

## 2. Add an eight-lane AVX2 backend

- Use one lane per agent for a shared prepared program. Select AVX2 only when the CPU and operating system support it. Compile the scalar fallback on all platforms.
- Start with verified branchless programs. Use the existing checked Blackboard reads to stage inputs. Leave jumps on the scalar path, run tails through that path, and replay a failing packet through the scalar evaluator before publishing any results. Replay preserves per-lane diagnostics and signed-zero behavior without introducing lane-specific error rules in the vector kernel.
- Record which programs can use the SIMD backend. Test successful packets, tails, unsupported programs, invalid views, malformed values, division by signed zero, nonfinite results, precise Int32 comparisons, subnormals, and signed-zero ties.

## 3. Capture the hotspot

- Guard Unreal Insights CPU scopes with `#if`. Use a disabled default and enable detailed events only in a trace build. Separate batch, SIMD packet, Blackboard staging, and scalar fallback scopes.
- Capture the checked SIMD backend under representative load. Record event counts and time by scope. Keep traces and timer exports separate from uninstrumented benchmark results. Use the measured costs to select the optimization.
- If checked load staging dominates, reuse the prepared offset and the exact layout and bounds checks across a packet. Keep canonical Bool and finite Float32 checks, unaligned-safe reads, and scalar replay for invalid input. Keep raw storage access private or read-only and preserve the original public checked reads.

## 4. Measure and verify

- Run force-scalar, checked SIMD, and optimized SIMD builds through one harness with identical inputs. Validate values and diagnostics before timing. Include small batches, full packets, tails, Blackboard-heavy expressions, Float32 operations, and a branch-heavy fallback.
- Save uninstrumented trial CSVs, median/P95 summaries, host and compiler settings, guarded trace files, and timer exports. Report percent latency reduction from scalar to checked SIMD and from checked SIMD to optimized SIMD separately. Report unchanged or slower workloads as measured.
- Verify standalone C++20 with warnings and precise FP flags, Win64 Editor automation, formatting, and whitespace. Keep the independent DLL consumer check deferred.

[Measured results and reproduction commands](../Tests/Standalone/ConditionVMBatchBenchmark.md)
