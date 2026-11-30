---
title: Navmesh particle filter (hypotheses)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [tracks.md, ../01-core-runtime/ports-and-contracts.md, ../06-spatial-reasoning/influence-maps-and-viewsheds.md]
related-adrs: [adr-0007-navmesh-particle-beliefs]
---

# Navmesh particle filter

## Purpose

When a target is out of sight, its possible location is **where a person could have gone along walkable space**. A particle filter on the navmesh represents that, sharpened by sound, sight, callouts and — critically — **negative evidence**.

## Responsibilities / Non-goals

**Responsible:** predict, update, resample, reinject; mode clustering; expected reappearance points; search-exhausted detection.

**Not responsible:** navmesh generation (Recast via `INavQuery`), viewshed construction (squad sensors), choosing search behaviour (HTN `Search`).

## Concepts

- **Predict:** particles move along the nav graph at plausible speed with a behaviour prior.
- **Positive evidence:** percept likelihood reweights particles.
- **Negative evidence:** "we look there and see nobody" cuts weights in observed cells.
- **Reinjection:** if total weight collapses, spawn wide with higher speed ("where did he go?").
- **Modes:** ≤4 weighted clusters for consumers.
- **Expected reappearance points:** where particles would exit occluded areas into our view (corners, door frames, bush edges).

## Data

```cpp
// Sketch
struct FBeliefParticle {
    uint32    NavPoly;
    FVector3f Pos;
    FVector3f Heading;   // movement tendency
    float     Weight;
};

struct FHypothesisMode { FVector3f Pos; float Spread; float Weight; uint32 NavPoly; };

struct FMotionPrior {                 // from TargetMotionModel + learning hooks
    float ContinueVel, TowardCover, AwayFromUs, TowardUsFlank, StayPut, TowardExits;
    float MaxSpeed;                   // kind/state dependent (wounded slower)
};
```

Pool: 256 particles per near agent, 512 per squad picture; ≤64 per track.

## Runtime

### Predict (2–5 Hz, workers, batched per squad)

For each particle: sample a behaviour from `FMotionPrior` (weights from track flags and **player profile**), step along nav adjacency for `dt * Speed` (speed sampled up to `MaxSpeed`), add small noise. Bias toward cover uses cover point density and foliage concentration.

| Prior | When it dominates |
|---|---|
| ContinueVel | Just lost sight of a mover |
| TowardCover | Default human |
| AwayFromUs | `Fleeing`, wounded |
| TowardUsFlank | `Pushing`, profile: aggressive flanker |
| StayPut | Camping, profile: camper |
| TowardExits | Extraction points, loot, origin |

### Update

- Sound wedge: `w *= Gauss(azimuth) * LogNormal(distance)`.
- Vision Glimpse/Noticed: local boost; Identified → collapse track to Visible.
- Callout: wedge from teammate's believed position, delay-adjusted.
- **Negative evidence:** particles in cells marked observed by the squad viewshed: `w *= (1 - ObservedStrength)`. High-weight particles optionally confirmed by a low-priority ray from the vision budget.

Viewshed source: squad grid (2–4 m cells) from members' eye positions and view directions using terrain horizon (O(1)), room/portal visibility indoors, foliage density (deep bush ≠ observed). Updated 2–4 Hz.

### Resample / reinject

- Systematic resampling when effective sample size `< 0.5 N`.
- If `ΣW < CollapseThreshold`: reinject `ReinjectCount` particles from last known position with `MaxSpeed * 1.5` and wider priors; count reinjections. After `MaxReinjections` with no evidence → **search exhausted** → track Stale.

### Clustering and outputs

k-means-lite (≤4) on positions with nav-distance check → modes. Expected reappearance points: particles whose next predicted step leaves occluded cells into our viewshed; aggregate by portal/corner/edge.

| Consumer | Uses |
|---|---|
| TQS `ThreatHypotheses` | Cover vs weighted modes |
| Search / Investigate | High-weight unobserved modes |
| HoldAngle / pre-aim | Expected reappearance points |
| Grenade / suppression | Strongest mode if confident |
| Squad sensors | `EnemyLost`, `FlankRisk(dir)`, `EnemyInBuilding` |

## Interfaces

- In: tracks, percept likelihoods, squad viewshed, `INavQuery` adjacency (polys, areas), motion priors, learning hooks.
- Out: modes, reappearance points, search-exhausted flag, trace records.

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| `PredictRate` | Hz | 3 | 2–5 |
| `ParticlesEngaged` | count | 48 | 16–64 |
| `ParticlesMinor` | count | 12 | 8–16 |
| `ObservedStrength` | 0–1 | 0.85 | 0.5–0.98 |
| `CollapseThreshold` | ΣW | 0.05 | 0.01–0.2 |
| `MaxReinjections` | count | 2 | 0–4 |
| `MaxModes` | count | 4 | 1–6 |

## Budgets

32 particles × few ops at 3 Hz is trivial; per-squad viewshed ≤ 0.05 ms worker time. Total workers ≤ 0.2 ms avg.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Nav tile not loaded (far) | Use coarse nav / Gaussian |
| Pool exhausted | Lowest-importance track → Gaussian |
| All particles in one unreachable pocket | Reinject |

## Debugging

Particles coloured by weight; modes with spread; reappearance points; viewshed overlay; reinjection events in trace.

## Tests & KPIs

- Scenario: target ducks behind wall → reappearance points include actual exit in ≥ 90% of seeds.
- Scenario: squad scanning a room → particles there drop below 5% weight.
- Property: total weight normalized; no particle off navmesh.
- KPI: search success time, belief error vs time.

## Modding

`TargetMotionModel` priors and speeds; profile hook strengths (capped, see learning doc).

## Open questions

- Use flow-field style precomputed nav distances for prediction at scale?

## See also

[tracks.md](tracks.md) · [learning-and-adaptation.md](learning-and-adaptation.md) · `06-spatial-reasoning/tqs/`
