---
title: Ballistics integration
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - aim-model.md
  - ../01-core-runtime/ports-and-contracts.md
related-adrs:
  - ../00-overview/decisions/adr-0001-ports-and-async-tickets.md
---

# Ballistics integration

## Purpose

The AI uses the **shared ECS ballistics** (drop, drag, time of flight, penetration through Box3D
materials, ricochets). This doc covers what the AI needs to *reason* about ballistics: holdover,
lead, bracketing at long range, penetration-aware shooting, and impact observation.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Holdover from estimated distance | Projectile simulation (ECS) |
| Lead from estimated velocity + time of flight | Damage model |
| Impact observation and bracketing correction | |
| Penetration queries for wallbang decisions | |
| Far-tier sampled shots consistent with near | |

## Concepts

### Long-range engagement (rare by doctrine)

The game's doctrine is **avoid long range** (> 200 m); only skilled/scoped shooters engage.

1. First shot: holdover from **estimated** distance and lead from **estimated** velocity → often a
   miss at 400 m+ for average skill.
2. **Observe impact** (dust, sparks) if the impact point is visible to the shooter.
3. **Bracketing:** correct distance and lead. Skilled: one step; rookies over/under-correct.
4. Supersonic crack + dust kicks warn the target before the second shot → counterplay window.
5. **Scope glint** is a light stimulus (sun angle × magnification) — both ways.

### Penetration-aware shooting

Physics port query returns the material stack along the line and total penetration loss for the
ammo type. Skilled AI shoots through wooden walls and thin doors at confident tracks; rookies
treat all cover as hard.

## Data

```cpp
// Sketch
struct FBallisticEstimate {
    float EstDistance, EstDistanceLogSigma;
    float TimeOfFlight;          // from weapon/ammo tables at EstDistance
    float DropAtDistance;        // holdover
    FVector3f LeadOffset;
};

struct FImpactObservation { FVector3f ImpactPos; FVector3f IntendedPos; uint32 Tick; bool bSeen; };
```

## Runtime

- Ammo/weapon tables (muzzle velocity, BC, drop table) cooked; AI reads them, never simulates.
- Bracketing state stored per (shooter, target track); reset on target relocation.
- Penetration query = ticketed physics port request (`QueryPenetration(line, ammo)`).
- **Far tier:** each shot samples a miss vector from the same error distribution and casts a
  simplified ballistic ray (drop only) at low rate; damage applied normally; tracers/sounds
  emitted if within the player's senses. Calibrated against near-tier arenas.

## Interfaces

| Direction | Data |
|---|---|
| In | Distance estimate (perception), track velocity, ammo tables, impact events from ECS |
| Out | Holdover/lead into aim point, wallbang feasibility to engagement decision |

## Parameters

| Parameter | Default | Range |
|---|---|---|
| Bracketing correction gain (skilled) | 0.9 | 0.5–1.0 |
| Bracketing correction gain (rookie) | 0.5 ± 0.3 | data |
| Max wallbang penetration loss accepted | 60% | 30–80% |
| Glint detection gain | ×8 | data |

## Budgets

Penetration queries ≤ 1 per wallbang decision; bracketing math negligible.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Impact not visible | No correction; reacquire normally |
| Penetration query ticket late | Treat as hard cover this tick |

## Debugging

Predicted vs actual impact markers; holdover/lead vectors; bracketing history per target.

## Tests & KPIs

- Arena: long-range first-shot hit rate per archetype within band; second-shot improvement.
- Calibration: far-tier sampled shots vs near-tier hit rates (same skill/range/stance).

## Modding

Ammo/weapon tables are data; penetration materials come from Box3D material data.

## Open questions

- Ricochet use by AI (deliberate) — out of scope by default.

## See also

- [Aim model](aim-model.md) · [Open-terrain tactics](open-terrain-tactics.md)
