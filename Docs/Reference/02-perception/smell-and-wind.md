---
title: Smell and wind
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - stimulus-bus.md
  - ../11-creatures/
  - ../12-environment/
related-adrs: []
---

# Smell and wind

## Purpose

Give creatures (and some special humans/dogs) a realistic sense of smell driven by a wind field, so **approaching from downwind**, **crossing water**, **not bleeding** and **bait placement** become real tactics. Decided by the user: full model (wind field + scent trails).

## Responsibilities / Non-goals

**Responsibilities:** wind field, airborne scent puffs, ground scent trails, emitter strengths, detection and direction, cast-and-surge / trail-following support.

**Non-goals:** creature decision logic (creature docs).

## Concepts

### Wind field

- Global wind (direction/speed from weather) + coarse per-region terrain modifier (valleys channel, ridges create lee), computed at tile stream-in from the heightfield.
- Indoors: no wind; scent diffuses slowly through the room/portal graph.

### Two channels

| Channel | Model | Use |
|---|---|---|
| Airborne plume | Emitters release **puffs** every 0.5–1 s; a puff drifts with wind, grows (diffusion), fades. Spatial hash | Detect upwind sources from far |
| Ground trail | Stamps on navmesh polygons with timestamp; decays; rain washes; water breaks | Tracking exact routes; fresher direction known |

### Emitters

Body (base), sweat (stamina use), **blood** (wounds, strong), carried food/meat, corpses (strong, growing with time), bait (designed strong), cooking (camps), smoke/chemicals (masking, optional).

### Detection

Creature samples concentration at its nose from nearby puffs. Above threshold → **smell percept with direction = upwind** (not source direction) → cast-and-surge behaviour (move upwind while scent present, zigzag across wind when lost). Trackers switch to trail following on fresh ground trails.

Smell percepts feed tracks with wide upwind wedges (same belief system).

## Data

```cpp
// Sketch
struct FWindSample { FVector2f Dir; float Speed; float Turbulence; };
struct FScentPuff  { FVector3f Pos; float Radius; float Strength; uint16 ScentType; FEntityHandle Source /*truth*/; uint64 BornUs; };
struct FTrailStamp { uint32 NavPoly; uint16 ScentType; float Strength; uint64 TimeUs; FEntityHandle Source /*truth*/; };

struct FSmellProfile {     // cooked per species
    float Threshold;
    float RangeMul;
    float TrailSkill;       // 0 none … 1 bloodhound
    uint32 AttractiveTypes; // bitmask: blood, meat, cooking, corpse
    uint32 AversiveTypes;   // smoke, chemicals
};
```

## Runtime

```
Emitters (Flecs side or AI side from snapshot): spawn puffs at cadence ∝ strength; stamp trails on poly enter.
Workers, 10–30 Hz:
  puffs: advect by wind sample, Radius += diffusion·dt, Strength *= decay
  creatures with smell: C = Σ puffs near nose (gaussian kernel) by type
  if C > threshold: percept(dir = −wind at nose, strength C, type)
Trail queries on demand: freshest neighbour poly direction.
Rain: trail decay ×k, puff decay ×k. Water polys: no stamps.
```

### Emitter cadence and strength

| Emitter | Strength (base units) | Cadence | Notes |
|---|---|---|---|
| Human body, idle | 1.0 | 1 puff / 1.5 s | Walking: 1 / 0.75 s |
| Human sprinting (sweat) | 1.6 | 1 / 0.5 s | Decays 30 s after stopping |
| Bleeding wound | +5.0 per bleed level | 1 / 0.5 s | Also trail stamps ×3 |
| Carried raw meat | 2.0 | 1 / 1 s | Inventory flag |
| Corpse | 2 → 8 over 6 h | 1 / 2 s | Static emitter record |
| Bait item | 6.0 | 1 / 0.5 s | Placed item, finite lifetime |
| Cooking (camp activity) | 4.0 | 1 / 1 s | Daily-life activity signature |
| Smoke / chemical mask | aversive 3.0 | 1 / 1 s | Masks other types in same puffs region |

### Creature tracking behaviours (verbs that consume smell)

- `CastAndSurge`: move upwind while concentration > threshold; on loss, zigzag crosswind with growing amplitude for up to N seconds.
- `FollowScent(trail)`: step to neighbour poly with freshest stamp of the target scent type; lose trail on water, after rain wash, or when age > max.
- `SniffArea`: idle variant that samples concentration in place (readable tell for the player).

### Indoor diffusion

Inside buildings, puffs are replaced by per-room scent concentration that leaks through open portals each tick (`leak = k × portalOpenness × Δconcentration`). Closed doors block most leakage, making shutting doors a valid counter to packs.

## Interfaces

- In: wind (weather), emitters (snapshot + events), navmesh poly ids, rain state.
- Out: smell percepts → beliefs; trail query API for tracking verbs (`FollowScent`).

## Parameters

| Name | Unit | Default | Range |
|---|---|---|---|
| PuffInterval | s | 0.75 | 0.3–1.5 |
| PuffLifetime | s | 60 | 20–180 |
| DiffusionRate | m²/s | 0.5 | 0.1–2 |
| TrailHalfLife | s | 600 | 120–3600 |
| RainTrailDecayMul | × | 6 | 2–20 |
| BloodStrengthMul | × | 5 | 2–10 |
| MaxPuffs (min spec) | count | 512 | 256–1024 |

## Budgets

≤ 0.1 ms avg / 0.2 ms peak core-time. Puff cap enforced; oldest/weakest culled first.

## LOD

Near: puffs + trails. Far: direction-only check (emitter within upwind cone & range). Very far: encounter detection modifier.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Puff cap reached | Cull weakest/oldest puffs first; counted in telemetry |
| Missing regional wind modifier | Use global wind |
| Navmesh poly id invalid (tile unloaded) | Skip stamp; trail resumes on next valid poly |
| Indoor room graph missing | Treat interior as single room |
| Emitter entity destroyed | Puffs keep drifting until lifetime ends (truth handle becomes stale; percept attributed to "unknown") |

## Debugging

Draw puffs (colour by type/strength), trail polys heatmap with age, per-creature concentration and threshold.

## Tests & KPIs

- Downwind walk approach undetected at 40 m; upwind detected (scenario).
- Crossing water breaks trail following.
- Bait placed upwind attracts creature within designed time.
- KPI: time-to-detection by smell vs wind angle and wounds.
- Property: puff count never exceeds cap; deterministic advection given the same wind seed.
- Closed door between pack and player reduces indoor scent detection below threshold.

## Modding

New scent types, species smell profiles, bait items as data. A mod scent type declares: id, base strength, decay, attractive/aversive species lists. Cook validates that every species smell profile references existing scent types.

## Open questions

- Whether humans with dogs get smell-derived tracks shared to the squad (recommended: via dog "alert" callout).

## See also

[special-senses.md](special-senses.md) · [../11-creatures/](../11-creatures/) · [../12-environment/](../12-environment/)
