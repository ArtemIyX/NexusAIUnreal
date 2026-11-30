---
title: Tactical Query System (TQS) — overview
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../../01-core-runtime/tickets.md, ../tactical-data-generation.md, ../influence-maps-and-viewsheds.md]
related-adrs: [adr-0005-own-tqs-instead-of-eqs]
---

# Tactical Query System (TQS)

## Purpose

TQS answers "which place/target is best?" questions: cover, firing positions, overwatch, flanking points, search points, grenade arcs, stack positions, escape points, spawn placement. It keeps the **EQS model** (contexts → generators → tests → scores) but runs **on the AI thread and workers**, batched across agents, asynchronous (tickets), budgeted, deterministic and **belief-based** (never reads ground truth).

## Why not UE EQS

| EQS (UE) | TQS |
|---|---|
| UObject items, per-query instance | SoA candidate buffers, pooled |
| Game thread, time-sliced | AI thread + workers |
| Synchronous world traces | Batched rays via `IPhysicsQuery`, ticketed |
| One path query per item | One bounded Dijkstra per context, looked up per candidate |
| Per-query normalization | Absolute ranges by default (predictable scores) |
| Actor contexts | Belief contexts (tracks, hypotheses) |

Authoring can still use the EQS graph editor (descriptor-only generator/test classes, cooked to TQS) — see [service-batching-cache.md](service-batching-cache.md#authoring).

## Concepts

| Term | Meaning |
|---|---|
| Context | A source of positions/entities: Querier, PrimaryThreat, ThreatHypotheses (weighted), SquadMembers, SquadLeader, Objective, AssignedSector, custom blackboard point |
| Generator | Produces candidates (points or entities) |
| Test | Filters and/or scores candidates; has a **cost class**: Cheap, Nav, Ray |
| Select mode | Best, TopN, WeightedRandomTopN, DistinctSpaced(N, minSpacing) |
| Query | Asset: generators + tests + select mode + TopK |

## Pipeline

```
Request (agent/squad, query id, params) → ticket
 1. Resolve contexts (snapshot/blackboard/beliefs)
 2. Generate → SoA candidates (cap 256)
 3. Cheap stage: filters, then cheap scores           (same tick)
 4. Nav stage: bounded Dijkstra → NavDistance, PathExposure  (ticket)
 5. Prune: branch-and-bound (max remaining score < K-th best → drop)
 6. Ray stage: top-K only (LOS, CanFireFrom, partial visibility) (ticket, physics batch)
 7. Select → result written to ticket → caller continues
```

The cooker **orders tests by cost class** regardless of authoring order.

## Scoring

```
final = Σ_i w_i × curve_i( clamp((raw_i − min_i)/(max_i − min_i)) ) / Σ_i w_i
```

- Filters are hard cuts (constraints), scores are preferences.
- Multi-item contexts aggregate per test: Min, Max, Avg, Weighted (by hypothesis probability).
- Seeded jitter + WeightedRandomTopN for variety (anti-predictability).

## Data (runtime)

Sketch:

```cpp
struct FTqsCandidates {           // SoA, pooled, capped
    uint32 Count;
    FVector3f* Pos; FVector3f* Normal; uint32* NavPoly; uint32* RefId;
    uint16* CoverMask; uint16* Flags;
    float* Score; float* MaxRemaining; uint8* Alive;
};

struct FTqsTest {
    uint16 TestId; uint8 Purpose /*Filter|Score|Both*/; uint8 CostClass /*Cheap|Nav|Ray*/;
    uint8 ContextAggregate; uint16 ContextId;
    float RangeMin, RangeMax, Weight; uint16 CurveLut;
    float FilterMin, FilterMax; uint32 ParamOffset;
};

struct FTqsQuery {
    uint16 FirstGenerator, NumGenerators, FirstTest, NumTests;
    uint16 TopK, MaxResults; uint8 SelectMode; float MinSpacing;
    uint8 LodVariantMask; uint8 Priority /*Emergency..Low*/;
};
```

## Interfaces

| Direction | Interface |
|---|---|
| In | `ITacticalQuery::Submit(agent, queryId, params) → FTicket` (from verbs, HTN operators, perception/search, LOD manager) |
| In | Tactical data, terrain data, influence/viewsheds, hazard fields, reservations, beliefs |
| Out | `INavQuery` (Dijkstra), `IPhysicsQuery` (ray batches) |
| Out | Result: ranked candidates (pos, refId, score) on the ticket |

## Parameters

| Parameter | Default |
|---|---|
| MaxCandidates | 256 |
| TopK (default) | 8 |
| Rays per query (cap) | 16 (min spec) / 32 |
| Queries started per tick | 32 (+ emergency queue, uncapped) |
| Squad cache lifetime | 0.5 s |

## Budgets

- AI thread orchestration ≤ 0.2 ms avg; workers ≤ 0.9 ms avg / 1.4 ms peak core-time per frame.
- Typical query latency: 1–3 AI ticks. **Emergency** (HazardEscape) ≤ 2 ticks guaranteed.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| No candidate passes filters | Result `Empty`; caller fallback (e.g. EscapeHazard → move away + prone) |
| Budget exceeded | Low-priority queries deferred (latency ↑); emergency never deferred |
| Tile tactical data pending | Use terrain/nav ring generators only |

## Debugging

TQS debugger: candidates coloured by score, filtered-out reasons, per-test raw/normalized/curve values, rays, timings, cache hits.

## Tests & KPIs

- Golden fixtures: world + contexts → ranked results (exact).
- Property: results never include reserved/invalid points when `NotReserved` is present; deterministic with same seed.
- KPIs: latency per priority, cache hit rate, rays per query, empty-result rate.

## Modding

Queries are data (override/add by ID). New generators/tests require C++ registration (hash-checked registry); scripts may provide low-rate custom scores (not in inner loops).

## See also

- [generators.md](generators.md), [tests.md](tests.md), [service-batching-cache.md](service-batching-cache.md), [query-catalogue.md](query-catalogue.md)
