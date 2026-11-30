---
title: Hazard framework
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 12-environment/environment-overview.md
  - 02-perception/stimulus-bus.md
  - 03-memory-beliefs/tracks.md
  - 01-core-runtime/condition-vm.md
related-adrs:
  - adr-0001-ports-and-async-tickets
---

# Hazard framework

## Purpose

Define the **one description** (`HazardDef`) and runtime model used for every environmental hazard and condition, so that new hazards (including mod hazards) are perceived, avoided, escaped and reported **without new AI code**.

## Responsibilities / Non-goals

**Responsibilities**
- `HazardDef` asset schema and cooking.
- Hazard instance registry (ECS) and spatial index.
- Hazard tracks (agent beliefs about hazards) and awareness levels.
- Field layers + forecast API.
- Generic responses (`EscapeHazard`, avoid, shelter) and derived facts.

**Non-goals**
- Applying damage/status (ECS gameplay).
- Specific behaviours of individual hazards beyond what data can express (scripts handle exotics).

## Concepts

- **Footprint**: shape + lethal radius + harm radius (sphere, capsule, cone, cell set, volume).
- **Time profile**: fuse / duration / intensity curve / growth model.
- **Drift**: none, wind-driven, scripted path (moving phenomena).
- **Counters**: what protects (hard cover, distance, prone, gas mask, rad suit, water, shelter).
- **Signatures**: perceivable traces with their own perception parameters.
- **Knowledge rule**: who knows without perceiving (faction intel, maps, species instinct).
- **Responses**: default reaction set, overridable per AwarenessProfile.

## Data

```cpp
// Sketch
struct FHazardDef {
    FName        Type;          // "FragGrenade", "Molotov", "Fire", "RadZone", "Emission", "Fog"...
    EHazardClass Class;         // Impending, DynamicArea, StaticArea, Moving, Regional, Ambient
    EUrgency     Urgency;       // Critical, High, Tactical, Strategic, Modifier

    FFootprint   Footprint;     // shape, LethalRadius, HarmRadius
    FTimeProfile Time;          // Fuse/Duration, IntensityCurve (LUT), Spread model id
    FDriftModel  Drift;         // None / Wind / Path

    TArray<FEffect>    Effects;    // DamageType+rate, Status, PerceptionMod (opacity, noise), MoveCost
    TArray<FCounter>   Counters;   // HardCover, Distance, Prone, GasMask, RadSuit, Water, Shelter
    TArray<FSignature> Signatures; // Visual / Audio / Smell / Device with loudness, size, light
    FKnowledgeRule     Knowledge;  // FactionIntel, MapKnown, SpeciesInstinct tags
    FResponseSet       Responses;  // Escape, Avoid, Shelter, Extinguish, ThrowBack, UseOffensively
};

struct FHazardInstance {          // ECS component set
    uint32    Id; uint16 DefId;
    FVector3f Position; FVector3f Velocity;
    float     StartTime, Intensity;
    uint32    Owner;              // thrower (truth; perception-only access)
    FFootprintState State;        // current radius/cells
};

struct FHazardTrack {             // per agent, AI-owned SoA
    uint32    HazardIdHint;
    uint16    BelievedType;       // may be wrong
    FVector3f PredictedCenter;  float PositionSigma;
    float     TimeToEffect;      float TimeSigma;  // skill-dependent
    float     PredictedRadius;   float Confidence;
    EAwareLevel Level;            // Suspected, Known, Imminent
    FProvenance Source;           // seen / heard / told / intel / instinct
};
```

### AwarenessProfile (per archetype / species)

| Field | Meaning |
|---|---|
| DetectableSignatures | which signature kinds this agent can perceive |
| RecognitionDelay / Accuracy | per hazard type |
| PredictionSkill | fuse estimate error, fire spread anticipation |
| HazardKnowledge | known anomaly types, region maps |
| Equipment flags | detector, dosimeter, gas mask, NVG, rad suit |
| Personality modifiers | reckless ignores radiation longer, cautious probes more |
| Species traits | fire fear, immunity, emission instinct |

## Runtime

### Awareness levels

```
UNAWARE ──signature perceived / told / intel──► SUSPECTED ──classified──► KNOWN ──TimeToEffect < T──► IMMINENT
```

### Pipeline

1. ECS hazard systems update instances, emit **signatures** as stimuli into the stimulus bus.
2. Perception processes stimuli (reaction delays, attention, error) and creates/updates **hazard tracks** via data association (same as entity tracks).
3. Knowledge/instinct injects tracks without perception (from faction intel / species data) at Known level with intel confidence.
4. Field layers sample instances into coarse grids at 5 Hz; forecast API extrapolates spread/drift.
5. Facts are derived per agent: `InHazard`, `TimeToEffect`, `TimeToEscape`, `EscapeAvailable`, `HazardOnCurrentPath`.
6. Decision layers react by urgency tier.

### Generic responses

| Response | Implementation |
|---|---|
| `EscapeHazard(track)` | TQS `HazardEscape`: candidates reachable before `TimeToEffect` outside predicted footprint, or behind hard cover vs blast center; prefer cover over distance; emergency queue |
| `AvoidHazard` | nav cost layer (blocked within forecast window) |
| `SeekShelter` | A-Life / squad goal with shelter reservations |
| `UseCounter` | equip gas mask, take anti-rad, go prone |
| `ReportHazard` | callout sound event (`Grenade!`, `Fire!`, `Gas!`, `Anomaly!`) |

### Field forecast API

```cpp
// Sketch
class IHazardFieldQuery {
public:
    virtual float Sample(EHazardField Field, const FVector3f& Pos, float TFuture) const = 0;
    virtual bool  SegmentBlocked(EHazardField Field, const FVector3f& A, const FVector3f& B,
                                 float TFrom, float TTo, float Threshold) const = 0;
};
```

## Interfaces

| Consumer | Uses |
|---|---|
| Vision | `Sample(SmokeOpacity/GasOpacity/Fog)` added to transmittance march |
| Hearing | Noise floor from fire, rain, thunder |
| Nav | Dynamic cost/blocked windows from fields |
| TQS | `HazardAt(t)`, `HazardOnPath`, `HazardEscape`, `ShelterAvailable` |
| Utility | Emergency bucket options generated per hazard track |
| Squad HTN | `RouteBlockedByHazard`, `PositionUntenable` facts |
| A-Life | Regional events, moving hazard records |

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Max hazard tracks per agent | count | 8 | 4–16 |
| Imminent threshold | s | 3 | 1–6 |
| Intel hazard confidence | 0..1 | 0.7 | 0.3–1 |
| Escape query time budget | ticks | 2 | 1–3 |

## Budgets

- Registry update ≤ 0.1 ms (Flecs side).
- Field layers ≤ 0.1 ms worker avg.
- Hazard tracks per near agent cost ≤ 2 µs/tick.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| No escape candidates | DiveProne / shield behind object |
| Misclassified hazard (smoke vs frag) | Track corrected on next evidence; reaction may be wrong — intended realism |
| Track pool full | Evict lowest urgency × confidence |

## Debugging

- Trace records: `HazardPerceived`, `HazardTrackUpdate`, `HazardEscapeQuery`, `HazardResponseChosen`.
- Overlays: footprint (true vs believed), forecast rings, escape candidates.

## Tests & KPIs

- Property: hazard tracks only created from stimuli, intel or instinct (never from registry truth).
- Escape query returns within budget for 100% of critical hazards in perf scenarios.
- Mod `HazardDef` without code is perceived and avoided in a generic scenario.

## Modding

- Add `HazardDef` assets; cook validates required fields (footprint, time, at least one signature or knowledge rule).
- Script hooks: `OnEnter`, `OnTick` (low rate, budgeted), `OnExpire`.

## Open questions

- Hazard tracks for hazards that cannot be seen (radiation without dosimeter): only intel/knowledge — confirm no "sixth sense".

## See also

- [environment-overview.md](environment-overview.md)
- [grenades-and-explosives.md](grenades-and-explosives.md)
- [../02-perception/stimulus-bus.md](../02-perception/stimulus-bus.md)
