---
title: Vision — candidates and ray scheduler
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - perception-overview.md
  - ../01-core-runtime/tickets.md
  - ../01-core-runtime/scheduler-and-budgets.md
related-adrs:
  - ../00-overview/decisions/adr-0001-ports-and-async-tickets.md
---

# Vision — candidates and ray scheduler

## Purpose

Decide **which observer–target pairs** to test and **which body points** to ray this tick, inside a hard global budget, while staying fair (no detection or aiming inconsistencies). Replaces Tarkov-style "60 Hz rays to every bone, fewer at distance".

## Responsibilities / Non-goals

**Responsibilities:** candidate selection, FOV zones, cheap prefilters, per-pair refresh rates, global ray budget, temporal coherence, fairness floor.

**Non-goals:** transmittance math (see [vision-foliage-density.md](vision-foliage-density.md)), detection stages (see [vision-detection-stages.md](vision-detection-stages.md)).

## Concepts

### Pipeline

```
Per perception tick (30 Hz, staggered):
1. Candidates  spatial index ∩ view range(light) ∩ FOV zones ∩ prefilters (horizon, room connectivity)
2. Scheduler   global budget; choose (observer, target, point) tests
3. Rays        Box3D solid ray (physics port, batched ticket) + foliage/smoke/fog march (own field)
4. Write       VisPair.PointT[], Visibility V
```

### FOV zones (relative to head, not body)

| Zone | Angle | Gain | Notes |
|---|---|---|---|
| Foveal | ±10° | 1.0 | detail |
| Central | ±30° | 0.6 | |
| Peripheral | up to ±100° | 0.2 × motion boost | very motion-sensitive |
| Outside | — | 0 | sound/reflex must turn head |

Species profiles override (prey ~300° FOV, nocturnal low-light).

### Prefilters (zero rays)

- Terrain horizon test: target behind ridge → skip.
- Room/portal connectivity: indoors, no visible portal chain → skip.
- Cap per observer: near 12, far 4; ranked by known threat > angular size > motion > zone.
- Known friendlies: very low rate (squad "where's my buddy").

### Body points

Head, chest, pelvis, L/R shoulder, L/R knee, weapon/hands (6–8) from the animated pose snapshot (approximate pose for far).

### Refresh rates

| Pair situation | Refresh | Points per refresh |
|---|---|---|
| Engaged (aiming/firing at it) | 20–30 Hz | 2 per tick round-robin (all within ~150 ms) |
| Identified, not engaged | 8–15 Hz | 1–2 round-robin |
| Noticed / Glimpse | 5–10 Hz | chest + 1 rotating |
| Candidate never seen | 2–5 Hz | chest + head |
| Far tier | 1–2 Hz | chest or squad centroid |

Priority = `stageWeight × threat × angularSize × (inFocus ? 1.5 : 1) × relevanceToPlayer`.

### Fairness

- Reduce **rate**, never correctness: every test is a real test.
- **Fairness floor:** a target that is shooting at this observer or is its engaged target gets full refresh at any distance.
- Distant targets are naturally hard to detect via small angular size, not via ray shortcuts.

### Temporal coherence

- Round-robin points with short decay for untested points.
- Static reuse: both moved < 10 cm and nothing dynamic nearby → reuse up to 200 ms.
- Symmetry: eye→chest ray of A↔B can serve both at low priority.

## Data

```cpp
// Sketch
struct FVisRequest { uint32 Observer, Target; uint8 PointIdx; FVector3f From, To; };
struct FRayBudget  { uint32 MaxPerFrame; uint32 Used; };

struct FObserverState {
    TFixedArray<FVisPair, 12> Pairs;     // see vision-detection-stages.md
    float LightAdaptation;               // looking into campfire → worse dark vision
};
```

## Runtime

```
Tick (AI thread):
  candidates = SelectCandidates(observers)                 // index + FOV + prefilters
  reqs = PriorityQueue(candidates × due points)
  batch = reqs.PopUpTo(RayBudget.Remaining)                // deterministic tie-break by (observer, target, point)
  ticket = Ports.Physics->SubmitRays(batch)                // runs in Flecs query phase, after physics step
  marchTicket = FoliageField.SubmitMarch(batch)            // workers
Next tick(s):
  on tickets ready: VisPair.PointT[p] = solidHit ? 0 : T_foliage
```

## Interfaces

- In: snapshot (eye pose, head dir, body points, light level), spatial index, horizon grid, room graph, budgets.
- Out: VisPair point transmittances; telemetry of deferred pairs.

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| RayBudget (min spec) | rays/frame | 1500 | 500–3000 |
| MaxCandidatesNear | pairs | 12 | 6–16 |
| StaticReuseWindow | ms | 200 | 0–300 |
| PeripheralMotionBoost | × | 4 | 1–8 |
| ViewRangeDay | m | 600 | 200–1000 |
| ViewRangeNightNoNVG | m | 60 | 20–150 |

## Budgets

Rays ≤ 1.2 ms avg / 2.0 ms peak core-time; selection ≤ 0.2 ms AI thread.

## LOD

Near: full. Far: squad-centroid rays 1–3 per squad pair at 1–2 Hz + horizon test; VisPairs created only when engaged. Very far: encounter probability. On promotion, VisPairs seeded from squad-level result.

## Weather / hazards

Fog, smoke and gas add density to the march; darkness shortens view range via light probe; flashlights/muzzle flash/fire light override.

## Failure modes & fallbacks

Budget exhausted → defer by priority (fairness floor exempt). Physics ticket late → keep previous values with decay.

## Debugging

Rays coloured (green clear, yellow foliage-attenuated, red solid), deferred count, per-pair refresh rate, "why can't he see me" dominant factor.

## Tests & KPIs

- Engaged targets refreshed ≥ 20 Hz under any load (property test).
- Ray budget never exceeded.
- KPI: budget saturation rate on min spec; average deferral latency.

## Modding

Vision profiles per species/archetype; body point sets per skeleton class.

## Open questions

- Pose source for far-but-visible agents (presentation LOD) — approximate pose table vs animation sample.

## See also

[vision-foliage-density.md](vision-foliage-density.md) · [vision-detection-stages.md](vision-detection-stages.md) · [../16-performance/](../16-performance/)
