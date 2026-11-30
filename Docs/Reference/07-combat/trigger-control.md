---
title: Trigger control
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - aim-model.md
  - engagement-decision.md
related-adrs: []
---

# Trigger control

## Purpose

Decide **when** to pull the trigger, burst length, cadence, and ammo discipline — from the aim
controller's own error estimate, the target size and the urgency of the situation.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Fire / don't fire per tick | Choosing mode (engagement decision) |
| Burst lengths and pauses | Recoil physics (weapon system) |
| Cadence for semi-auto | Reload decision (utility; see hands doc) |
| Ammo budgets for suppression jobs | |

## Concepts

```
Fire if:  SelfErrorEstimate (projected at target distance) < AcceptableError
AcceptableError = TargetSize × Discipline(skill, personality)
                × Urgency(threat aiming at me, close, shooting → accept worse shots)
```

| Situation | Behaviour |
|---|---|
| Calm, distant, skilled | Waits for convergence; single precise shots; rested if possible |
| Under fire, close threat | Fires early; short bursts while converging |
| Full-auto at range | Bursts of 2–4, pause to re-converge |
| Point blank | Long bursts; recoil climbs; acceptable |
| Semi-auto | Next shot when error back below threshold (recoil recovery) |
| MG sustained | Bursts 4–6, pauses; rapid only while manoeuvre element moves |

## Data

```cpp
// Sketch
struct FTriggerState {
    uint8  BurstRemaining;
    float  CooldownUntil;
    uint16 AmmoBudgetLeft;      // from suppression job
    uint8  RoundsInMagBelief;   // own ammo knowledge (low skill may "lose count")
};
```

## Runtime

- Runs at 60 Hz for engaged agents after `UpdateAim`.
- Requires `CanFire` from snapshot (not reloading, not traversing, not sprinting).
- Emits `TriggerPress/Release` commands; ECS weapon system fires real projectiles.
- **Magazine awareness:** AI knows its ammo (self-knowledge is not a truth leak); low-skill agents
  may misjudge and get a dry-fire surprise (sound event `DryFire` audible to enemies).
- **Suppression jobs** carry duration + ammo budget; trigger control stops when exhausted.

## Interfaces

| Direction | Data |
|---|---|
| In | `SelfErrorEstimate`, target angular size, urgency facts, fire mode, `CanFire`, ammo |
| Out | Trigger commands, ammo budget consumption, `KnownToEnemy` increments |

## Parameters

| Parameter | Default | Range |
|---|---|---|
| Discipline (veteran) | 0.6 | 0.3–1.2 |
| Urgency multiplier max | 2.5 | 1–4 |
| Auto burst at range | 3 | 2–5 |
| MG sustained burst | 5 | 3–8 |
| Re-converge pause | 0.25 s | 0.1–0.6 |

## Budgets

≤ 1 µs per engaged agent per tick.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Jam (snapshot) | Stop; utility picks `ClearMalfunction` or sidearm |
| Ammo budget exhausted | Report job done; utility re-evaluates |

## Debugging

Trigger decision trace: self error vs acceptable error, urgency, burst counter, budget left.

## Tests & KPIs

- Metamorphic: higher urgency → earlier first shot (never later).
- KPI: rounds per hit per archetype and range; suppression ammo usage per job.

## Modding

Discipline/burst parameters per archetype/doctrine are data.

## Open questions

- Should rookies sometimes empty the mag in panic (morale Panic state)? Default: yes via Panic subtree.

## See also

- [Aim model](aim-model.md) · [Hands and weapon handling](hands-and-weapon-handling.md)
