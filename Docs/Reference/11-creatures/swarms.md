---
title: Swarms
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../01-core-runtime/ports-and-contracts.md, ../01-core-runtime/ecs-contract.md, ../02-perception/perception-overview.md, ../03-memory-beliefs/memory-overview.md]
related-adrs: []
---

# Swarms

## Purpose

Rats, insects and other masses: **one brain per swarm**, members as ECS boids, density simulation beyond budget. Mods may define 1000-rat swarms; the engine keeps it affordable and consistent in multiplayer.

## Responsibilities / Non-goals

**Responsibilities**: swarm brain, flow field, boid members, density fallback, aggregate stimuli, area tracks for observers, contact damage, rendering hints, MP replication rules.
**Non-goals**: VAT rendering implementation.

## Concepts

- **Swarm brain** perceives via a few sample points (smell, sound, vision), chooses target/goal (hunt, flee fire, eat corpse, return to nest).
- **Shared flow field** toward target from nav (one per swarm).
- **Members**: ECS boids (separation, cohesion, flow following) on the Flecs movement-only grid.
- **Density fallback**: above the simulation budget, extra members become a **density field** (still deal damage, render as mass).
- **Aggregate stimuli**: one continuous "swarm" sound source with loudness from count.
- **Area track**: human AI perceives the swarm as one area entity (moving region with density) → area tactics (fire, grenades, retreat, close doors).
- **Contact damage**: density query per victim (members within radius), batched.

## Data

```cpp
// Sketch
struct FSwarmDef { FName Species; int32 MemberCount; float Speed; float ContactDps; float FearOfFire; FName RenderSet; };
struct FSwarmState {
    uint32 Id; FVector3f Centroid; FBox3f Bounds; float Density; int32 Simulated, Virtual;
    uint32 Target; ESwarmGoal Goal; FFlowFieldHandle Flow;
};
```

## Runtime

```cpp
// Sketch
void TickSwarmBrain(FSwarmState& S, const FSwarmDef& D, FSwarmCtx& C) {
    S.Goal = ChooseGoal(S, C);                      // hunger, fire fear, target scent
    if (C.TargetMovedSignificantly(S)) S.Flow = C.Nav.RequestFlowField(S.Bounds, GoalPos(S));
    const int32 Budget = C.Budgets.SwarmBoidsAvailable();
    S.Simulated = FMath::Min(D.MemberCount, Budget);
    S.Virtual   = D.MemberCount - S.Simulated;      // density only
    C.EmitContinuousSound(S.Centroid, LoudnessFromCount(D.MemberCount));
}
// ECS side (Flecs): boids follow flow + separation; contact damage = density query per victim.
```

- Swarm brain rate 10–30 Hz; boids in ECS each frame (≤ 0.2 µs/member).
- Fire/light fear: flow field avoids fire cells; strong fear stimuli split/route swarm.

### Multiplayer

Server-authoritative: centroid, bounds, density, target, damage. Clients simulate individual members locally from replicated swarm state (seeded) — gameplay exact, visuals approximate.

## Interfaces

Reads: nav flow fields, hazard fields (fire), stimuli. Writes: area tracks (observers), sound events, damage via ECS.

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Simulated boid cap (min spec, total) | count | 1500 | — |
| Contact radius | m | 1 | 0.5–3 |
| Swarm brain rate | Hz | 15 | 5–30 |
| Fire fear | — | 0.9 | 0–1 |

## Budgets

Swarm brain ≤ 30 µs; boid ≤ 0.2 µs; network: one swarm state.

## Failure modes & fallbacks

Budget exhausted → more virtual members; no flow field → direct steering toward target.

## Debugging

Swarm overlay: centroid, bounds, density heatmap, simulated vs virtual counts, flow field arrows.

## Tests & KPIs

- 1000-rat worst-case scenario stays within budgets.
- Human squads perceive one area track, not 1000.
- KPIs: swarm damage per minute, cost per swarm.

## Modding

`SwarmDef` data; member count may exceed budget (density fallback); cook warns modder.

## Open questions

- Swarms consuming corpses (remove corpse records over time)?

## See also

[archetypes.md](archetypes.md), [ecology-and-populations.md](ecology-and-populations.md)
