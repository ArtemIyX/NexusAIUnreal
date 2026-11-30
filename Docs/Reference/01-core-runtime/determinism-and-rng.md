---
title: Determinism and RNG
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [snapshot-and-commands.md, tickets.md, threading-and-frame-timeline.md, ../14-tools/debugging/deterministic-replay.md]
related-adrs: [adr-0001-ports-and-async-tickets, adr-0009-brain-body-split-with-ecs]
---

# Determinism and RNG

## Purpose

The AI must be **deterministic given its inputs**: the same snapshots, stimulus buffers and ticket results must produce the same decisions, in the same order, regardless of worker thread count or timing. This enables:

- [deterministic replay](../14-tools/debugging/deterministic-replay.md) of bug reports with breakpoints,
- counterfactual replay for tuning ([sensitivity and regression](../15-testing-quality/sensitivity-and-regression.md)),
- non-flaky scenario and arena tests,
- reproducible A-Life worlds from a seed.

Note: the *world* (physics, animation) does not have to be deterministic; the AI is deterministic **relative to recorded inputs**.

## Responsibilities / Non-goals

**Responsibilities**: AI input recording boundary, ordering rules, RNG streams, forbidden operations, CI enforcement.
**Non-goals**: lockstep networking determinism of the whole game.

## Concepts

### The AI input boundary

Everything the AI reads that comes from outside the brain:
1. Snapshot buffers.
2. Stimulus event buffers.
3. Ticket results.
4. Configuration (cooked assets, seeds, preset).

Record these ⇒ replay the AI exactly.

### Ordering rules (decision C)

| Place | Rule |
|---|---|
| Snapshot rows | Sorted by entity ID at build |
| Stimulus events | Sorted by (sim time, source ID) at publish |
| Ticket completions | Processed sorted by ticket index each tick |
| Command merge | Sorted by (agent ID, seq) |
| Parallel-for results | Merged by agent ID; no "first finished wins" |
| A-Life event queue | Priority queue keyed by (time, event ID) with stable tie-break |
| Hash maps iteration | Never used for decision order; iterate sorted keys or arrays |

## Data

### RNG streams

```cpp
// Sketch — counter-based RNG (stateless), e.g. Philox/Squirrel-style hash.
struct FAIRng
{
    uint64 Seed;
    FORCEINLINE uint32 U32(uint32 Stream, uint32 Counter) const { return Hash3(Seed, Stream, Counter); }
    FORCEINLINE float  Float01(uint32 Stream, uint32 Counter) const { return (U32(Stream, Counter) >> 8) * (1.0f / 16777216.0f); }
};

// Streams are derived, never shared mutable state:
//   AgentStream = Hash(AgentRecordSeed, SystemId)
//   Counter     = Tick * 16 + LocalIndex
```

| Stream | Used by |
|---|---|
| Agent × Perception | Localization error, classification errors |
| Agent × Utility | Weighted random selection, weight jitter |
| Agent × Aim | OU wander noise |
| Squad × HTN | Method random choice among ties |
| World seed × A-Life | Encounters, combat rounds, loot rolls, materialization |
| World seed × Generation | Legends, POI slots, populations |

Counter-based RNG means no RNG state needs to be saved or synchronized across threads; results depend only on (seed, stream, counter).

## Runtime

### Forbidden in brain code

- Wall-clock time (`FPlatformTime::Seconds`, `FDateTime::Now`) — use `Snap.SimTime` / tick index.
- Global RNG (`FMath::Rand`) — use streams.
- Pointer-address-based ordering or hashing.
- Iterating `TMap`/`TSet` to make decisions.
- Floating-point reductions in nondeterministic order (parallel sums) — use per-chunk sums merged in fixed order.
- Reading game state outside ports.

A static analysis rule (lint) flags these APIs in the AI module.

### Floats

Determinism is required on the **same binary and platform** (replay, CI). Cross-platform bit-equality is not a goal. Compiler flags: no fast-math reassociation for the AI module.

### Decision hashes

Each tick, a 64-bit hash is accumulated over decisions: selected options, transitions, plans, commands (type, agent, intent ID, quantized payload). CI compares per-tick hashes between runs.

## Interfaces

| Reads | Writes |
|---|---|
| Recorded inputs, seeds | Decision hash stream, recorder files (dev) |

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| `Det.HashEveryTick` | bool | true (dev/CI), false (shipping) | — |
| `Det.RecordWindowSec` | s | 60 | 10–600 |
| `Det.WorldSeed` | u64 | from world gen | — |

## Budgets

Hash accumulation < 0.02 ms per tick. Recorder (dev): compressed snapshot deltas, ~1–3 MB/s.

## Failure modes & fallbacks

| Failure | Behavior |
|---|---|
| Hash divergence in CI | Test fails; tool bisects to first divergent tick and system |
| Nondeterministic API in brain code | Lint error |
| Replay binary mismatch | Replay refuses with message (build ID in recording header) |

## Debugging

- Divergence report: first tick, first system, agent, the two decision records.
- Replay tool: step tick by tick with the C++ debugger attached.

## Tests & KPIs

- Determinism test: same seed with worker counts 1/2/4/8 ⇒ identical hash streams over a 10-minute soak.
- Replay test: record a scenario, replay, compare hashes.
- KPI: CI determinism failures (target 0).

## Modding

Mod scripts receive a seeded RNG API only; wall clock is unavailable in the sandbox.

## Open questions

- Should we record ticket results or re-execute queries against recorded physics state? (Recording is simpler and chosen for now.)

## See also

[Deterministic replay](../14-tools/debugging/deterministic-replay.md) · [Snapshot and commands](snapshot-and-commands.md) · [Tickets](tickets.md) · [Test strategy](../15-testing-quality/test-strategy.md)
