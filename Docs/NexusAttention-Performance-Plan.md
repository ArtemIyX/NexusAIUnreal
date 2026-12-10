# NexusAttention performance plan

Baseline commit `637cd95` on `AI-10`. Three Unreal Insights captures collected 101 samples per workload. The table shows the median of the three capture means and the largest observed sample. A sample includes fixture work, attention submit, and release.

| Workload | Listeners × cues | Mean sample | Peak sample | Hotspots to address |
|---|---:|---:|---:|---|
| Focused crowd | 100 × 8 | 0.056 ms | 0.109 ms | Validation, scoring, and scheduling at 17 µs |
| Saturation, depth 2 | 600 × 32 | 0.798 ms | 1.204 ms | Validation, scoring, and scheduling at 261 µs, admission construction and ordering at 155 µs, inbox ranking at 115 µs |
| Directional saturation, depth 2 | 600 × 32 | 0.766 ms | 1.190 ms | Validation, scoring, and scheduling at 379 µs, admission construction and ordering at 131 µs |
| Replacement pressure, depth 64 | 600 × 32 | 1.026 ms | 2.376 ms | Admission and insertion at 294 µs, validation, scoring, and scheduling at 263 µs, admission construction and ordering at 133 µs |

The reference gives the shared cognitive perception stage 0.6 ms average and 1.0 ms peak on the AI thread. Use the synthetic traces to target bottlenecks and assess budget headroom with a representative gameplay trace. [Implementation plan and budget](NexusAttention-Implementation-Plan.md)

## 1. Freeze the baseline and split the coarse timers

1. Save a tracing-disabled Release baseline from `637cd95`. Keep the same input sequence, listener count, caps, compiler flags, and hardware for every comparison. Alternate baseline and candidate runs after warmup. Record P50, P95, P99, output digests, lane counts, and post-prepare allocations. Attach the raw CSV to the performance report.
2. Keep the existing Unreal Insights phase scopes for comparable totals. Use an opt-in diagnostic capture for finer measurements. Break apart cue validation, category lookup, quadrant and focus geometry, habituation recovery, curve and score evaluation, and deadline calculation. For queue admission, separate lane dispatch, first-full index construction, weakest-entry checks, and successful replacements. Break out eligible compaction from ranking if the depth-2 overflow case still spends significant time in ranking.
3. Guard detailed scopes and counters with `#if` in the Unreal profiling bridge. Sample representative submissions or aggregate counters per sample to limit event overhead. Verify changes with the original coarse scopes and with tracing disabled. Track category and bucket reuse, offers per full lane, heap builds and replacements, and ordered versus reordered input.
4. Capture one representative gameplay workload when the live integration is available. Record the AI thread's perception cost, attention cost, offered cues, lane depths, and the number of listeners processed each frame. Keep the automation fixture as a repeatable pressure test.

**Gate** Each fixture produces the same digests and queue counts across runs. Detailed captures identify what drives the coarse timers. The portable core and benchmark build without Unreal headers.

## 2. Fuse admission construction and canonical-order detection

1. In `BuildAdmissions`, check each key against the previous key while appending the admission record. For already ordered input, finish with one traversal. Preserve direct duplicate detection on the sorted prefix.
2. After an inversion, finish gathering candidates, sort by the existing canonical key, then scan for duplicates. Reject a duplicate before scoring starts, including one hidden by the original input order. Keep the existing canonical order for per-cue failures, diagnostics, and habituation processing.
3. Measure ordered, reversed, shuffled, and mostly ordered bursts. Include duplicate keys before and after the first inversion, a request with both a duplicate and an invalid cue, and retries after failure. Compare failure status, diagnostics, and state with the baseline.

**Gate** Ordered 32-cue batches spend less time preparing admissions. Shuffled and one-cue cases show no repeatable regression beyond baseline run-to-run variation.

## 3. Reduce full-lane work under replacement pressure

1. Use the new counters to determine whether index construction or accepted replacement dominates. Keep the linear comparator and current indexed backend as comparison controls. Run depth 2, 16, and 64 with rejection-only, replacement-heavy, mixed, and sparse full-lane offers. Add 32 and 128 as threshold probes where supported.
2. If replacement dominates, update the payload in the same weakest slot and repair the heap from its root with one sift-down. The root is the weakest-ranked index, so making that entry stronger can only move it down. Reuse the existing priority comparator and its lowest-slot tie rule. Keep due-release order, retained entries, and all counters identical.
3. If first-full index construction dominates, benchmark scanning the first few full-lane offers and building the index only once there is enough work to amortize it. Derive a crossover from sparse and dense measurements. Consider caching the index across submissions only if builds remain a material cost. A cache needs an explicit validity rule for release, reorder, reset, and rebind before it is safe.
4. If depth-2 inbox ranking is still material, benchmark a fixed-size winner scan for tiny caps against the current partial sort. Emit winners in the same canonical priority order. Leave the existing selection path in place for capacities where it is faster.

**Gate** Depth-64 replacement improves end-to-end P50 and P95. Sparse and shallow lanes stay within baseline variation. Tests compare physical slot selection, exact ties, drop and replacement counters, releases, and retries against the linear reference. Release remains a monitor-only stage unless a representative trace identifies it as material.

## 4. Remove repeated work from directional scoring

1. If category lookup accounts for a material share, try a submit-local last-category cache first. Compare homogeneous, alternating, and mixed-category batches. Keep the prepared profile's binary search on misses. Look up a category and its slot together where the measurement supports it. Include missing and sparse IDs in correctness checks.
2. If habituation recovery is material, reuse the exact fixed-point recovered level for a category/quadrant bucket within one submit. Compute it lazily from the pre-submit snapshot and reuse it during commit where equivalent. Size scratch storage during preparation. Invalidate reuse at every submit attempt, including a retry at the same timestamp, and cover rebind and reset. Apply all existing increments once, including increments from cues shed by the inbox.
3. Optimize curve evaluation or deadline calculation only if the detailed capture identifies either as a hotspot. For curves, compare specialized prepared zero-, one-, or two-point evaluation where applicable with the current evaluator, preserving arithmetic order and endpoints. For deadlines, retain checked additions for every currently checked cue, including a cue that will be dropped later. Preserve canonical error precedence and failure atomicity.
4. Preserve exact cone and quadrant ties, threshold equality, salience bits, and decision flags. Keep the existing scalar path as the reference. Revisit SIMD only if a gameplay capture isolates vector arithmetic as a material cost in submit after these changes.

**Gate** Directional saturation improves end-to-end P50 and P95. Use scalar parity for diagnostics, scores, retained and released keys, deadlines, and state. Mixed categories, vertical and missing bearings, odd batch lengths, exact boundaries, and retries all match the baseline.

## 5. Verify the combined result

- Run portable C++20 Debug and Release builds and the full standalone suite. Run the Unreal Development Editor build and scoped `NexusAI.Attention` automation with tracing disabled and enabled.
- Profile each accepted change separately and the combined result on the same fixtures. Compare idle and focused crowd, repetition, directional focus and saturation, and the rejection and replacement depth sweep. Report per-stage and end-to-end times, memory changes, allocation counts, and any regressions.
- Treat a repeatable improvement in the targeted stage and workload as the merge gate. Use paired measurements and baseline variation to interpret small changes. Preserve deterministic priority, diagnostics, queue and release behavior, failure atomicity, public APIs, and zero allocations after preparation.
- Use the gameplay trace to report remaining headroom against the shared perception budget. If attention still consumes too much budget, use measured cue volumes and lane pressure to guide a separate host scheduling or configuration decision. Keep stimulus dropping and timing policy out of these optimizations.
