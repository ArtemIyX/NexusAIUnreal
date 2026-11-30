---
title: Fire and molotov
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 12-environment/hazard-framework.md
  - 12-environment/grenades-and-explosives.md
  - 02-perception/vision-foliage-density.md
related-adrs: []
---

# Fire and molotov

## Purpose

Define how molotovs and fire are represented as dynamic area hazards, how fire spreads (wind-driven), how it affects perception and navigation, and how AI reacts to and uses fire.

## Responsibilities / Non-goals

**Responsibilities**: molotov signatures, fire cell field, spread model inputs for AI forecast, perception effects (light, smoke, noise), responses, offensive use.

**Non-goals**: VFX, burn damage application (ECS), material flammability authoring (art/world data).

## Concepts

- **Molotov**: Impending hazard in flight (burning rag = light signature), shatter sound on impact, then spawns a **Fire** hazard instance at splash.
- **Fire**: dynamic area represented as cells in the fire field layer.
- **Burning status**: an agent on fire (ECS status) — triggers Emergency responses.
- **Fire forecast**: predicted fire footprint at future time `t` from spread rate + wind.

## Data

```cpp
// Sketch
struct FFireCell {           // 1 m grid, per active fire region
    uint8  Intensity;        // 0..255
    uint8  Fuel;             // remaining
    uint16 BurnTimeLeft;     // ticks
    uint8  Flammability;     // from surface material (dry grass, wood, fuel, concrete=0)
};
```

Fire `HazardDef` effects: burn damage, burning status, **light emission**, heat shimmer (minor vision noise), crackle sound (noise floor), smoke volume (vision opacity, drifts with wind), nav blocked.

## Runtime

### Spread (ECS-side simulation, AI reads results)

- Cells ignite neighbours by flammability × intensity × **wind alignment** (wind field).
- Rain slows/stops spread; water stops it.
- Cell budget: beyond cap, fires burn out faster (graceful degradation).

### Forecast

`Sample(Fire, pos, t)` extrapolates spread from current front + rate + wind → used by TQS and nav: "this path will be burning when I get there".

### Perception effects

| Effect | Mechanism |
|---|---|
| Light at night | Fire is a light source in the light probe → reveals both sides |
| Light adaptation | Agents looking into fire see worse into dark |
| Smoke | Opacity added to vision transmittance march |
| Crackle | Raises local noise floor (masks footsteps) |
| Rag light in flight | Bright visual signature → molotovs easier to spot than frags |

### Responses

| Situation | Response |
|---|---|
| Standing in / next to fresh fire | `ExitFire` (Emergency): nearest non-burning, non-forecast cell |
| On fire | Panic run (low discipline) or roll / find water (trained); morale hit |
| Fire blocks route or doorway | Nav blocked for forecast duration → squad HTN replans (flank, wait) |
| Fire spreading toward position | Relocate upwind, abandon position (tactical) |
| Night fire lights area | Sneaking agents avoid lit zones; others use it to spot enemies |
| Creatures | Strong fear (intimidation model) → molotov as barrier vs packs |

### Offensive use

- `ThrowMolotov(target)`: flush enemies from buildings/cover, block approaches, create barriers vs creatures.
- Rules: wind-aware (do not throw upwind into own position), not near friendly paths, hands rule, callout per doctrine.

## Interfaces

- Fields: `Fire`, `SmokeOpacity`, `Light`.
- Facts: `InHazard(Fire)`, `HazardOnCurrentPath`, `PositionUntenable`.
- TQS tests: `HazardAt(Fire, t)`, `UpwindOf`.
- Verbs: `ExitFire`, `ThrowItem(Molotov)`, `ExtinguishSelf`, `ExtinguishTeammate` (squad job).

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Fire cell size | m | 1 | 0.5–2 |
| Max active fire cells | count | 2048 | 512–4096 |
| Forecast horizon | s | 10 | 2–30 |
| Panic-run chance when burning (low discipline) | % | 60 | 0–100 |
| Fear on fire (creatures) | 0..1 | species | — |

## Budgets

- Fire simulation (ECS) ≤ 0.2 ms; AI forecast sampling ≤ 0.05 ms worker per query batch.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Cell budget full | New ignitions shorter duration |
| No non-burning cell reachable | Run through thinnest fire edge toward water/upwind |

## Debugging

- Overlay fire cells, forecast front at t+5/t+10, smoke volumes, light contribution.
- Trace: path rejections due to forecast fire.

## Tests & KPIs

- Molotov in doorway → route blocked, squad replans, no agent paths through active/forecast cells.
- Dry field fire spreads downwind; agents relocate upwind.
- Pack facing molotov barrier → flee or wait unless starving.
- KPIs: fire deaths/hour, molotov usage success (flush rate).

## Modding

Fire variants (chemical fire, anomaly fire) via `HazardDef` + flammability tables.

## Open questions

- Should fire destroy foliage density (burned bushes stop concealing)? Proposed: yes, update foliage field.

## See also

- [grenades-and-explosives.md](grenades-and-explosives.md)
- [ambient-conditions.md](ambient-conditions.md)
- [../11-creatures/creature-brain-and-drives.md](../11-creatures/drives-and-courage.md)
