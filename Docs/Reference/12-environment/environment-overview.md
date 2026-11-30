---
title: Environment awareness — overview
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 02-perception/perception-overview.md
  - 03-memory-beliefs/tracks.md
  - 04-decision/utility/utility-ai.md
  - 06-spatial-reasoning/tqs/tqs-overview.md
  - 09-alife-lod/world-graph.md
related-adrs:
  - adr-0001-ports-and-async-tickets
  - adr-0004-dual-utility-selection
---

# Environment awareness — overview

## Purpose

Give every AI agent (human, creature, swarm, hazard brain) a **single, uniform way** to become aware of and react to the environment: thrown grenades, molotovs and fire, anomalies, radiation, gas, emissions, darkness, rain, fog, wind and storms.

The central rule:

> Everything environmental is a **hazard or condition** described by the same data (`HazardDef`). Agents become aware of it **only through perception, knowledge or instinct** — never automatically — and react through the existing systems (reflexes, utility, TQS, squad HTN, A-Life).

## Responsibilities / Non-goals

**Responsibilities**
- Define the hazard taxonomy and the common `HazardDef` description.
- Define awareness sources (perception / knowledge / instinct) and awareness levels.
- Define urgency tiers and which decision layer handles each tier.
- Provide field layers and forecast APIs other systems consume (vision opacity, noise floor, nav costs, TQS tests).
- Provide derived facts for decision layers.

**Non-goals**
- Simulating damage and status effects — done by ECS gameplay systems (AI only *reacts*).
- Rendering/VFX of fire, gas, weather.
- Weather and time-of-day simulation itself (AI reads the resulting values).
- Player-side psychological effects (player character systems).

## Concepts

| Concept | Meaning |
|---|---|
| **Hazard** | Anything that can harm or hinder: grenade, fire, anomaly, radiation zone, gas, emission |
| **Condition** | Ambient modifier that is not a threat: darkness, rain, fog, wind, thunder |
| **HazardDef** | Authored asset describing footprint, time profile, effects, counters, signatures, knowledge rule, default responses |
| **Hazard instance** | Runtime entity in the ECS hazard registry |
| **Signature** | How a hazard can be perceived (visual, audio, smell, device) |
| **Hazard track** | An agent's belief about a hazard (position, type, time-to-effect, confidence) |
| **Awareness level** | Unaware → Suspected → Known → Imminent |
| **Urgency tier** | Critical / Tactical / Strategic / Modifier |
| **Field layer** | Coarse grid with per-type values (fire, smoke opacity, gas, radiation, anomaly danger, light) plus forecast |

### Taxonomy

| Class | Examples | Time scale | Typical urgency |
|---|---|---|---|
| Impending | Frag, flashbang, molotov in flight, UGL round, barrel about to explode | 0.5–5 s | Critical |
| Dynamic areas | Fire, gas cloud, smoke, burning fuel | seconds–minutes | High / tactical |
| Static areas | Anomalies, radiation zones, electrified areas, deep water | persistent | Tactical / navigation |
| Moving phenomena | Wandering black hole, drifting gas, migrating anomalies | minutes–hours | Tactical / strategic |
| Regional events | Emission (blowout), storms | minutes | Strategic → critical |
| Ambient conditions | Darkness, rain, fog, wind, thunder | continuous | Modifier |

### Three paths of awareness

| Source | Examples |
|---|---|
| Perception | See grenade in flight, hear bounce, see flames, dosimeter clicks, smell gas, see distortion |
| Knowledge | Faction anomaly maps, radio emission warnings, "I walked here before" |
| Instinct | Animals sensing emission early, creatures avoiding anomalies innately |

### Urgency tiers

| Tier | Handled by | Latency | Examples |
|---|---|---|---|
| Critical | Reflex path → Emergency utility bucket (top rank) | reaction delay only | Grenade landed near, on fire, molotov splash |
| Tactical | Utility considerations, TQS, path costs, squad HTN replans | 0.1–1 s | Fire spreading, gas drifting, smoke, anomaly on route |
| Strategic | A-Life goals, squad missions, doctrine | seconds–minutes | Emission countdown, night falling, fog, storm |
| Modifier | Perception/tactics parameters | continuous | Light level, noise floor, fog density, wind |

## Data

See [hazard-framework.md](hazard-framework.md) for `HazardDef`, hazard instances, hazard tracks and field layers.

## Runtime

```
ECS hazard registry (instances, spatial index)
   ├─► Signature emitters → stimulus bus → perception → hazard tracks (per agent)
   ├─► Field layers (fire, smoke, gas, radiation, anomaly danger, light) + forecast API
   │       consumers: vision ray march, hearing noise floor, nav cost profiles, TQS tests
   └─► Ambient/regional state (light, fog, rain, wind, thunder, emission phase)
Derived facts (blackboard): InHazard, ImminentHazard, TimeToEffect, TimeToEscape, EscapeAvailable,
   HazardOnCurrentPath, LightLevelHere, VisibilityRange, NoiseFloorEnv, EmissionCountdown, ...
```

The **key decision ratio** used everywhere: `TimeToEffect / TimeToEscape` — above 1 escape is possible, below 1 choose last-resort options (dive prone, shield).

## Interfaces

| Direction | Interface |
|---|---|
| In | Hazard registry snapshot (positions, footprints, intensity), ambient state, stimulus events |
| Out (facts) | See list above, written to blackboard via cooked offsets |
| Out (fields) | `IHazardFieldQuery::Sample(type, pos, tFuture)` used by TQS, nav cost, perception |
| Out (events) | `HazardImminent`, `HazardEntered`, `EmissionPhaseChanged` HFSM events |

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Field grid cell size | m | 1 (fire), 4 (gas/rad) | 0.5–8 |
| Field update rate | Hz | 5 | 1–10 |
| Forecast horizon | s | 10 | 2–30 |
| Imminent threshold (TimeToEffect) | s | 3 | 1–6 |

## Budgets

| Item | Budget |
|---|---|
| Active hazard instances | 256 (min spec) |
| Fire cells | 2048 |
| Field layers update | ≤ 0.1 ms worker time avg |
| HazardEscape queries | emergency queue, return ≤ 2 AI ticks |

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| HazardEscape query over budget | Move directly away from hazard + go prone |
| Field budget exceeded | Fires burn out faster; gas dilutes faster |
| Unknown hazard type in mod | Treated by generic response (avoid footprint) and logged |

## Debugging

- Field overlays per type with forecast animation.
- Per-agent hazard tracks: believed vs true position/time.
- `TimeToEffect / TimeToEscape` ratio label above agent.
- Ambient values at cursor (light, fog, noise floor, wind).

## Tests & KPIs

- Unperceived grenade → no reaction before detonation (truth-leak guard).
- Perceived grenade → escape/prone success rate within band.
- No agent paths through active or forecast fire.
- KPIs: hazard deaths/hour by type, grenade outcomes by skill, engagement range by weather.

## Modding

New hazards are new `HazardDef` assets; awareness and responses come from the generic pipeline. Exotic logic via sandboxed script hooks (on-enter, low-rate on-tick).

## Open questions

- Do vehicles ever become hazards (fuel explosion) — currently no vehicles in scope.
- Should AI use detectors' audio as signatures players can hear (shared sound)? Proposed: yes.

## See also

- [hazard-framework.md](hazard-framework.md)
- [grenades-and-explosives.md](grenades-and-explosives.md)
- [fire-and-molotov.md](fire-and-molotov.md)
- [anomalies-radiation-gas.md](anomalies-radiation-gas.md)
- [emission-and-regional-events.md](emission-and-regional-events.md)
- [ambient-conditions.md](ambient-conditions.md)
