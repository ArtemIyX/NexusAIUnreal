---
title: TQS service — batching, priorities, caching, authoring
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [tqs-overview.md, ../../01-core-runtime/tickets.md, ../../01-core-runtime/scheduler-and-budgets.md]
related-adrs: [adr-0005-own-tqs-instead-of-eqs]
---

# TQS service

## Purpose

All queries in an AI tick go to **one TQS service**. It batches work across agents, shares Dijkstras, merges ray requests into one physics batch, caches results per squad, enforces budgets and priorities, and supports LOD variants.

## Runtime

```
AI tick k:
 1. Collect new requests (priority queue: Emergency > Combat > Squad > Ambient > Low)
 2. Resolve contexts (AI thread)
 3. Parallel-for over queries (workers): generators + cheap stage
 4. Dedupe Dijkstra requests (origin poly + profile + maxCost) → Nav jobs → tickets
 5. When Nav done: nav tests + prune
 6. Merge ray requests of all queries → one IPhysicsQuery batch (query phase of the frame)
 7. When rays done: ray tests + select → complete query ticket
```

Typical latency 1–3 AI ticks. Steps run as continuations; no query blocks the AI thread.

### Priorities and budgets

| Priority | Examples | Budget rule |
|---|---|---|
| Emergency | HazardEscape (grenade, fire) | Never deferred; uses precomputed EscapeRing; ≤ 2 ticks |
| Combat | FindCover, FindFiringPosition, GrenadeArc | Within per-tick cap, ordered by agent relevance |
| Squad | SelectEntry, Stack, DeadGroundCorridor, Overwatch | Within cap |
| Ambient | Daily life slots, patrol points | Deferred first |
| Low | MaterializePoint (spawn), search refinements | Deferred when over budget |

When over budget: defer lower priorities to next tick (latency increases, results stay correct).

### Squad cache

Key: `(QueryId, SquadId, ThreatDirBucket(16), AreaCell(16 m))`. Lifetime 0.5 s. Invalidated when the threat belief moves > X m, a reserved point changes owner, or cover is invalidated. Each member still applies `NotReserved` on read, so a cached result never hands a reserved point.

### Distinct-spaced selection (squad assignment)

`DistinctSpaced(N, minSpacing)`: greedy pick by score with spacing; then the squad operator assigns results to members by distance (greedy or small Hungarian) and reserves them. One query serves a whole bound/stack-up.

### LOD variants

The cooker can emit variants per tier: far-tier variant drops Ray tests (masks + horizon only); very far does not query (A-Life uses region data).

### Determinism

Queries processed in sorted order (priority, agent id); ray results consumed by ticket id order; seeded jitter per (agent, query, tick).

## Authoring

**Option A (start):** reuse the UE **EQS graph editor** with descriptor-only subclasses of `UEnvQueryGenerator` / `UEnvQueryTest` that hold parameters (own param types, not `FAIDataProvider` bindings). The cooker reads the `UEnvQuery` asset and emits `FTqsQuery`. Phase-1 bonus: descriptors can implement real EQS behaviour for prototyping on the game thread.

**Option B (fallback):** own data asset (`UAITacticalQuery`) with `FInstancedStruct` arrays edited in the details panel.

**Editor preview:** because TQS reaches the world only through ports (with UE default implementations), the real cooked TQS can run in the editor viewport with "querier" and "threat" markers — EQS testing pawn equivalent running the real runtime.

Sketch:

```cpp
UCLASS() class UAITacticalQuery : public UDataAsset {
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, meta=(BaseStruct="/Script/AI.AITqsGeneratorDesc")) TArray<FInstancedStruct> Generators;
    UPROPERTY(EditAnywhere, meta=(BaseStruct="/Script/AI.AITqsTestDesc"))      TArray<FInstancedStruct> Tests;
    UPROPERTY(EditAnywhere) int32 TopK = 8;
    UPROPERTY(EditAnywhere) ETqsSelectMode SelectMode = ETqsSelectMode::Best;
    UPROPERTY(EditAnywhere) float MinSpacing = 0.f;
    UPROPERTY(EditAnywhere) ETqsPriority Priority = ETqsPriority::Combat;
};
```

## Interfaces

`ITacticalQuery::Submit / Cancel`, results via ticket; consumers: verbs, HTN operators, search, LOD manager, daily life.

## Budgets

See [tqs-overview.md](tqs-overview.md#budgets). Dijkstras ≤ 8 per tick (min spec), queries started ≤ 32 per tick.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Ticket cancelled (verb exited) | Drop work at next stage boundary; release nothing (queries hold no reservations) |
| Physics batch delayed | Query waits; emergency falls back to geometric escape |

## Debugging

Service panel: queue depth per priority, deferred counts, cache hit rate, Dijkstra dedupe ratio, rays used vs budget.

## Tests & KPIs

- Emergency latency ≤ 2 ticks under synthetic overload.
- Cache never returns reserved points (property).
- KPIs: p50/p99 latency per priority, cache hit rate, dedupe ratio.

## See also

[tqs-overview.md](tqs-overview.md), [query-catalogue.md](query-catalogue.md)
