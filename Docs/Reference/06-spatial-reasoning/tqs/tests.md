---
title: TQS tests
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [tqs-overview.md]
related-adrs: [adr-0005-own-tqs-instead-of-eqs]
---

# TQS tests

## Purpose

Tests filter and score candidates. Each test processes the **whole candidate buffer** (SIMD-friendly loops), declares a cost class, and produces **raw values in physical units**. Normalization (absolute ranges) and curve LUTs are applied by the TQS core, never by the test.

## Responsibilities / Non-goals

- **Responsibilities:** compute raw values; declare cost class, param layout, multi-context support.
- **Non-goals:** normalization, weighting, selection, reservations of results.

## Contract

Sketch:

```cpp
using FTqsCheapFn = void(*)(const FTqsCtx&, const void* Params, const FTqsCandidates&, float* OutRaw);
using FTqsNavFn   = void(*)(const FTqsCtx&, const void* Params, const FDijkstraResult&, const FTqsCandidates&, float* OutRaw);
using FTqsRayFn   = void(*)(const FTqsCtx&, const void* Params, const FTqsCandidates&, FRayBatchBuilder&);   // build
using FTqsRayEval = void(*)(const FTqsCtx&, const void* Params, const FRayBatchResult&, float* OutRaw);       // consume

struct FTqsTestInfo { FName Name; ECostClass Cost; FParamLayout Layout; bool bSupportsMultiContext; };
```

Every test may be used as **Filter** (FilterMin/FilterMax on raw), **Score** (range + curve + weight) or **Both**. Multi-item contexts aggregate with `Min`, `Max`, `Avg`, `Weighted` (by hypothesis probability).

## Cheap tests

### NotReserved
- **Params:** `IgnoreOwn` (bool). **Raw:** 0/1. **Contexts:** none.
- **Algorithm:** reservation table lookup by `RefId` (cover/slot/portal).
- **Use:** filter in every positional query. **Pitfall:** cached squad results must re-run this on read.

### NotInvalid
- **Raw:** 0/1. **Algorithm:** cover invalidation flags. **Use:** with CoverPoints.

### CoversFrom(ctx)
- **Params:** `HeightRequired` (Low/High/Either). **Raw:** 0..1. **Contexts:** PrimaryThreat, ThreatHypotheses (Weighted).
- **Algorithm:** quantize direction candidate→ctx to 16 buckets; check `CoverMask` bit (and neighbours with 0.5 weight).
- **Use:** FindCover, FindFiringPosition. **Pitfall:** approximation — confirm top-K with `LineOfSight`.

### TerrainHidden(ctx)
- **Raw:** 0..1 (margin-scaled). **Algorithm:** horizon test from candidate toward ctx.
- **Use:** open-field cover, dead ground. **Pitfall:** standing-eye horizon; prone exposure overestimated.

### Distance(ctx)
- **Raw:** m. **Range typical:** 0–100. **Use:** proximity preferences. **Pitfall:** use NavDistance when walls matter.

### WeaponRange(ctx)
- **Params:** weapon from snapshot. **Raw:** 0..1 fit to effective band. **Use:** firing positions.

### RangeToDesiredBand(ctx)
- **Params:** doctrine band (m, e.g. 30–150). **Raw:** m outside band (0 inside). **Use:** open-terrain range management.

### SquadSpacing
- **Params:** `MinSpacing` (m, 2–8). **Raw:** m to nearest squadmate or their reserved point.
- **Use:** avoid clustering (grenade safety). **Pitfall:** include *reserved* points, not only current positions.

### InfluenceMap(layer)
- **Params:** layer (Threat, DangerMemory, Control, Cleared). **Raw:** 0..1 sampled bilinear.
- **Use:** avoid kill zones, prefer control. **Pitfall:** squad window bounds — outside = neutral.

### InEnemyViewshed
- **Raw:** 0..1 exposure at candidate (estimated enemy viewshed). **Use:** approach, bound, overwatch.

### HazardAt(t)
- **Params:** `ArrivalTime` (from Distance/speed estimate, s). **Raw:** 0..1 hazard intensity forecast.
- **Use:** all movement queries. **Pitfall:** fire spreads — always evaluate at arrival time.

### SkylineSilhouette(ctx)
- **Raw:** 0..1 (1 = silhouetted against sky from ctx). **Algorithm:** horizon data above candidate head vs ctx elevation.
- **Use:** avoid in overwatch/observation.

### FlankAngle(ctx, baseline)
- **Params:** baseline (BOF position → enemy). **Raw:** deg (0–180). **Use:** DeadGroundCorridor ends, SupportByFire (≥ 60° lanes).

### Protection
- **Raw:** 0..1 material class. **Use:** prefer hard cover. **Pitfall:** foliage = 0.

### Concealment
- **Raw:** 0..1 foliage density. **Use:** sneaking, ambush, tree lines.

### HeightAdvantage(ctx)
- **Raw:** m (candidate − ctx). **Use:** overwatch; creatures (climbers) preferences.

### FacingDot(dir)
- **Raw:** −1..1. **Use:** security sectors, scan coverage.

### ParticleWeight(track)
- **Raw:** 0..1 summed weight within 4 m. **Use:** search, grenade target.

### Unsearched
- **Raw:** s since cell observed/cleared. **Use:** search sweeps.

### ActivityFit
- **Raw:** 0..1 (needs, personality, friends present). **Use:** daily life slots.

## Nav tests (bounded Dijkstra, shared per origin/profile)

### NavDistance(origin)
- **Params:** `Profile`, `MaxCost`. **Raw:** m path length; unreachable = +∞ (filter out).
- **Algorithm:** lookup candidate `NavPoly` in shared Dijkstra result. **Pitfall:** poly granularity ±1–2 m.

### PathExposure(origin, profile)
- **Raw:** accumulated exposure (viewshed × length) along Dijkstra tree. **Use:** approach, flank, cover choice.

### ReachableBefore(t)
- **Params:** `TimeBudget` (s), gait. **Raw:** 0/1. **Use:** HazardEscape (Emergency).

## Ray tests (top-K only, batched)

### LineOfSight(ctx, pose)
- **Params:** pose (Stand/Crouch/Prone), body points (2–4). **Raw:** 0..1 transmittance (solid + foliage + smoke).
- **Rays:** per candidate × points; counts against cap. **Use:** confirm cover (filter: blocked).

### CanFireFrom(ctx)
- **Params:** peek pose (from cover flags). **Raw:** 0..1. **Use:** FindFiringPosition, SupportByFire.

### ArcClear
- **Raw:** 0/1. **Algorithm:** sweep sphere along arc segments (ceiling, obstacles, bounce-back toward thrower).
- **Use:** GrenadeArc, SmokeThrow. **Pitfall:** mandatory indoors.

### NotVisibleToPlayers
- **Raw:** 0/1. **Algorithm:** rays from every player eye to candidate body points (+ frustum check).
- **Use:** MaterializePoint. **Pitfall:** must include scoped view extension.

### PenetrationLoss(ctx, ammo)
- **Raw:** 0..1 energy loss through material stack. **Use:** wallbang decisions (skilled agents).

## Budgets

- Cheap tests: ≤ 2 µs per 256 candidates each.
- Nav tests: lookups only; Dijkstra cost belongs to the service.
- Ray tests: rays count against per-query cap (16/32) and global ray budget.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Ray budget exhausted | Ray tests deferred (latency); emergency queries have none |
| Missing layer data | Test returns neutral raw (documented per test) |

## Debugging

Per test: raw, normalized, curve output, weight, filter result per candidate.

## Tests & KPIs

- Unit test each test function with fixtures; property tests for raw ranges.
- Metamorphic: moving the threat behind a wall increases `CoversFrom` and decreases `LineOfSight`.
- KPI: time per test, filter cut rate.

## Modding

New tests: C++ registration. Script-provided custom scores allowed only as **Cheap** tests evaluated on cached facts (no world queries).

## See also

[generators.md](generators.md), [query-catalogue.md](query-catalogue.md)
