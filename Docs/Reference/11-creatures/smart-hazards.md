---
title: Smart hazards (exotic entities)
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../12-environment/environment-overview.md, ../02-perception/perception-overview.md, ../09-alife-lod/lod-tiers-and-relevance.md]
related-adrs: []
---

# Smart hazards (exotic entities)

## Purpose

Exotic entities — living tree, nature turret, wandering black hole, anomaly fields — are **smart hazards**: sensors + a small rule HFSM + minimal state. No beliefs, no planning, no long memory. They integrate with perception, influence maps, navigation and A-Life.

## Responsibilities / Non-goals

**Responsibilities**: hazard brain model, sensors, rule HFSM, effects, A-Life integration of moving hazards.
**Non-goals**: hazard field layers and forecasting (environment-awareness docs) — reused here.

## Concepts

| Hazard | Sensors | Behaviour |
|---|---|---|
| Living tree | Proximity, tremor (footsteps), sound | Dormant → alert (rustle tell) → vine grab within reach (grab system) → drag to core; fire hurts it |
| Nature turret | Motion-only vision arc, LOS rays | Slow rotation, charge-up glow tell, fires projectiles with simple lead, ignores stationary targets |
| Wandering black hole | None / mass attraction | Random walk or world-graph route, pulls Box3D objects (force field), distorts sound/perception, damages core entrants |
| Anomaly fields | Proximity, objects entering | Trigger effects |

## Data

```cpp
// Sketch
struct FHazardBrainDef {
    TArray<FHazardSensor> Sensors;     // Proximity(r), Tremor(threshold), Sound(threshold), MotionVision(arc, range)
    FHfsmProgramRef Rules;             // tiny program: Dormant/Alert/Act/Cooldown
    TArray<FEffectRef> Effects;        // grab, projectile, force field, damage, stimuli
    FDangerFootprint Danger;           // written to influence maps/nav costs
    FALifeMovement Movement;           // static, wander, route (for moving hazards)
};

struct FHazardBrainState { EHazardMode Mode; float Cooldown; uint32 LastTriggerTick; uint32 Target; };
```

## Runtime

- Ticks at 10–30 Hz near; event-driven when nobody near.
- Sensors read snapshot/stimuli directly (cheap): proximity via AI spatial index; turret uses a few LOS rays from the ray budget.
- Rules HFSM uses standard verbs where possible (grab uses the grab system; projectiles use the weapon system).

```cpp
// Sketch
void TickHazardBrain(FHazardBrainState& S, const FHazardBrainDef& D, FHazardCtx& C) {
    switch (S.Mode) {
    case EHazardMode::Dormant: if (AnySensorTriggered(D, C, S.Target)) { S.Mode = EHazardMode::Alert; C.EmitTell(D); } break;
    case EHazardMode::Alert:   if (C.TimeInMode() > D.AlertSec) S.Mode = EHazardMode::Act; break;
    case EHazardMode::Act:     ExecuteEffects(D, C, S.Target); S.Mode = EHazardMode::Cooldown; S.Cooldown = D.CooldownSec; break;
    case EHazardMode::Cooldown:if ((S.Cooldown -= C.Dt) <= 0) S.Mode = EHazardMode::Dormant; break;
    }
}
```

### Integration

- Emit stimuli (sounds, light, psi noise) into the bus.
- Write danger into influence maps and nav costs → humans and creatures route around.
- Creatures: species knowledge avoids known hazards; some species live near anomalies (lair bonus).
- Moving hazards exist in **A-Life** as records on the world graph with events and rumours; they **can kill squads** they cross; squads reroute when aware.

## Interfaces

Reads: spatial index, stimuli, physics port. Writes: effects (ECS), stimuli, danger layers, A-Life events.

## Parameters

| Parameter | Unit | Default | Range |
|---|---|---|---|
| Tree reach | m | 4 | 2–8 |
| Turret charge-up | s | 1.2 | 0.5–3 |
| Turret arc | deg | 120 | 30–360 |
| Black hole speed | m/min | 20 | 1–100 |
| Pull radius | m | 30 | 5–80 |

## Budgets

≤ 5 µs per hazard brain tick (15 µs peak); turret ≤ 4 rays per tick.

## Failure modes & fallbacks

Missing effect → hazard stays dormant with cook warning; moving hazard blocked → re-route on world graph.

## Debugging

Hazard overlay: sensors ranges, mode, cooldown, danger footprint, A-Life path for moving hazards.

## Tests & KPIs

- Turret ignores stationary targets.
- Squads aware of black hole route avoid forecast corridor.
- KPIs: hazard deaths/hour by type.

## Modding

New hazards fully in data; exotic effects via sandboxed scripts.

## Open questions

- Can hazards be destroyed or tamed (burn the living tree)?

## See also

[archetypes.md](archetypes.md), [melee-and-grabs.md](melee-and-grabs.md), [ecology-and-populations.md](ecology-and-populations.md)
