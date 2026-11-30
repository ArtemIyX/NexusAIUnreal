---
title: Anomalies, radiation, gas and water
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 12-environment/hazard-framework.md
  - 03-memory-beliefs/episodic-spatial-social.md
  - 06-spatial-reasoning/exposure-aware-pathfinding.md
related-adrs: []
---

# Anomalies, radiation, gas and water

## Purpose

Define AI awareness and behaviour for **persistent and moving area hazards**: anomalies (static and moving, including exotic smart-hazard phenomena like the wandering black hole), radiation zones, gas clouds, and water/swamp.

## Responsibilities / Non-goals

**Responsibilities**: knowledge-based awareness, detection via devices/visuals, probing behaviour (bolt throwing), nav costs, dose reasoning, gas drift avoidance, offensive use (luring through anomalies).

**Non-goals**: anomaly effect simulation, artifact spawning (A-Life/world), exotic hazard brains (see creatures smart hazards).

## Concepts

| Hazard | Awareness via | Key behaviour |
|---|---|---|
| Anomaly (static) | Faction maps, personal memory, detector beeps, visual distortion, sound | Avoid known; probe suspected with bolts |
| Anomaly (moving) | Tracking as moving hazard with forecast | Avoid forecast corridor |
| Radiation | Dosimeter clicks, intel, markers | Minimize dose; anti-rad meds; don't hold positions |
| Gas cloud | Sight (haze), smell (species), coughing of others | Mask, escape upwind/perpendicular |
| Water / swamp | Terrain data | Slow, loud, scent breaks, no fighting in water |

## Data

```cpp
// Sketch
struct FAnomalyKnowledge {      // faction intel / personal memory
    uint32    AnomalyId;
    FVector3f Center; float Radius;
    uint16    Type;             // known type, or Unknown
    float     Confidence;       // stale maps decay
    uint32    LastConfirmed;
};
```

Radiation field: coarse grid (4 m) intensity (Sv/h-like units). Gas field: concentration grid, advected by wind, diluted over time.

## Runtime

### Anomalies

1. **Known** anomalies → nav cost very high / blocked; TQS filter `HazardAt`.
2. **Unknown** → detection: detector beep (proximity signature) → Suspected; visual distortion (skill) → Suspected/Known; sound (crackle/hum).
3. **Probing**: suspected anomaly on route → `ProbeAnomaly` verb: stop, throw bolt (physics item via Box3D), observe reaction, classify, mark safe path; personal memory updated, reported to faction intel.
4. **Blunders**: rookies without detector/knowledge can walk into anomalies — intended, measured.
5. **Combat**: desperate agents may accept anomaly risk on escape (utility trade-off). Skilled stalkers lure enemies through known fields (`PathThroughHazardForEnemy` TQS test).

### Radiation

- Path cost ∝ expected dose; positions inside radiation penalized for holding.
- Utility: `TakeAntiRad` when dose high and meds available; rad suit counter.
- Reckless personalities accept more dose.
- A-Life routing uses dose cost on world graph edges.

### Gas

- Drift with wind field; dilution over time.
- Counter: gas mask (equip as `UseCounter`). Without: escape upwind or perpendicular to wind.
- Offensive: gas grenades/anomalies to flush buildings.

### Water / swamp

- Movement cost (depth, mud), splashing = loud footsteps, scent trails broken, fire stopped, drowning in deep water.
- Tactical rule: never be caught in water under fire (exposure × slowness cost).

### Moving phenomena (wandering black hole)

- Smart hazard (rule brain) + A-Life record moving on world graph.
- Forecast corridor published as danger + nav cost; squads reroute; A-Life events and rumours.
- Can kill squads it crosses (user decision); population inflow continues.

## Interfaces

- Fields: `AnomalyDanger`, `Radiation`, `GasConcentration`, `GasOpacity`.
- Facts: `RadDose`, `InHazard(Gas)`, `GasProtected`, `SuspectedAnomalyAhead`.
- Verbs: `ProbeAnomaly`, `UseCounter`, `EscapeHazard`.
- Memory: anomaly knowledge in spatial memory + faction intel.

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Detector range | m | 15 | 5–30 |
| Bolt probe pause | s | 3 | 1–8 |
| Rookie blunder chance per unknown anomaly crossing | % | 10 | 0–30 |
| Anti-rad dose threshold | rel | 0.6 | 0.3–0.9 |
| Gas mask equip time | s | 2 | 1–4 |

## Budgets

- Anomaly knowledge per faction ≤ 2 000 entries; fields within environment budget.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Stale map (anomaly moved) | Detected on approach, map corrected |
| No path avoiding radiation | Accept dose with min-time route, use meds |

## Debugging

- Overlay known vs true anomalies per faction, radiation & gas grids, probing events.

## Tests & KPIs

- Veteran with detector probes and passes; rookie without detector blunders at designed rate.
- Gas drift → agents escape upwind; masked agents stay.
- KPIs: anomaly deaths per archetype, average dose per expedition.

## Modding

New anomaly types = `HazardDef` + knowledge tags; probing response generic.

## Open questions

- Do creatures that "live near anomalies" get immunity flags per anomaly type? Proposed: species data.

## See also

- [hazard-framework.md](hazard-framework.md)
- [emission-and-regional-events.md](emission-and-regional-events.md)
