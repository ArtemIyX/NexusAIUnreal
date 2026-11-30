---
title: Ambient conditions (darkness, weather)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 12-environment/environment-overview.md
  - 02-perception/vision-detection-stages.md
  - 02-perception/hearing-reception-masking.md
  - 11-creatures/smell-and-wind.md
related-adrs:
  - adr-0006-foliage-density-field
---

# Ambient conditions

## Purpose

Define how **darkness, rain, fog, wind, thunderstorms and snow/mud** modify AI perception and tactics. Ambient conditions are **modifiers, not threats**: they change parameters of perception and decision-making, with near-zero per-agent cost.

## Responsibilities / Non-goals

**Responsibilities**: mapping ambient values into perception parameters, tactical/doctrine adaptations, light discipline, NVG use.

**Non-goals**: weather simulation, time-of-day, rendering.

## Concepts

| Condition | Source value | Consumers |
|---|---|---|
| Light | Light probe grid (custom renderer port) + dynamic lights (fires, flashlights) | Vision gain, light adaptation |
| Rain | Regional intensity 0..1 | Noise floor, scent wash, minor vision |
| Fog | Density (regional + local) | Vision transmittance term |
| Wind | Direction + speed (+ terrain modifier) | Smell, smoke/gas drift, fire spread, sound carry |
| Thunder | Event stream | Noise floor spikes, lightning illumination |
| Snow / mud | Surface state | Visible footprints, movement speed |

## Data

```cpp
// Sketch
struct FAmbientState {          // global + per-region overrides, published in snapshot
    float     RainIntensity, FogDensity, WindSpeed;
    FVector2f WindDir;
    float     SunElevation;      // day/night
    uint32    LastThunderTime; float ThunderLoudness;
    uint8     SurfaceState;      // dry, wet, mud, snow
};
```

## Runtime

### Effects table

| Condition | Perception | Tactics |
|---|---|---|
| Darkness / night | Vision gain ↓ via light probe; flashlights, muzzle flashes, campfires ↑↑; hearing relatively more important | Shorter engagement ranges; **light discipline**; NVG advantage; night ambushes; creatures more active |
| Rain | Noise floor ↑ (hearing range ↓), vision slightly ↓, scent washed | Stealth approach easier, trackers lose trails, leisure moves indoors |
| Fog | Vision range ↓↓ (fog term in transmittance), sound unaffected | Engagement ranges collapse, closer approach possible, doctrine may attack in fog, guard requirements ↑ |
| Wind | Smell range/direction, sound slightly louder downwind | Smoke/gas drift, fire spread, approach creatures from downwind |
| Thunderstorm | Thunder masks gunshots; lightning flash briefly lights everything | Attacks timed with thunder (skilled), sudden exposure |
| Snow / mud | Footprints visible → visual trail tracking | Slower movement, tracking by sight |

### Light discipline (night)

- Utility decides flashlight use: needs to see (indoors, dark CQB) vs revealing position.
- Doctrine: military uses NVG if equipped; bandits use flashlights freely; stalkers mixed.
- Lights are light signatures in vision (seen from far, through foliage with reduced σ).

### Vision integration

`Transmittance = exp(−(σ_foliage + σ_smoke + σ_fog) · dl)` along vision rays; light probe sample at target multiplies contrast; muzzle flash/flashlight are separate light percepts.

### Hearing integration

`NoiseFloor = max(EnvironmentAmbient(rain, wind, fire, generator), recent loud sounds, own actions)`; thunder adds short spikes.

## Interfaces

- Snapshot: `FAmbientState`.
- Facts: `LightLevelHere`, `VisibilityRange`, `NoiseFloorEnv`, `IsNight`.
- TQS weights by condition (fog: closer positions acceptable).

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Night vision gain multiplier (no NVG) | × | 0.25 | 0.05–0.5 |
| Rain noise floor add | dB | +12 at 1.0 | 0–20 |
| Fog σ at density 1 | 1/m | 0.03 | 0.005–0.1 |
| Thunder masking window | s | 1.5 | 0.5–3 |
| Light adaptation recovery | s | 5 | 1–20 |

## Budgets

Global values only; zero per-agent cost beyond existing perception math.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Light probe unavailable | Use sun elevation + artificial light list |

## Debugging

- At-cursor readout: light, fog, noise floor, wind; overlay of effective vision range per agent.

## Tests & KPIs

- Fog shifts engagement range distribution closer.
- Rain reduces hearing detection distances.
- Night: light discipline violations counted per doctrine.
- KPIs: engagement range by weather, detection time by light.

## Modding

New conditions via regional `HazardDef` with Modifier urgency and perception modifiers.

## Open questions

- Temperature/cold as need driver (campfire) — handled by daily life needs; confirm source value.

## See also

- [environment-overview.md](environment-overview.md)
- [../02-perception/vision-foliage-density.md](../02-perception/vision-foliage-density.md)
- [../07-combat/open-terrain-tactics.md](../07-combat/open-terrain-tactics.md)
