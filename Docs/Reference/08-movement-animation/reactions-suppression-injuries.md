---
title: Hit reactions, suppression posture and injuries
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [intents-and-body-channels.md, locomotion-and-avoidance.md]
related-adrs: []
---

# Hit reactions, suppression posture and injuries

## Purpose

Physical reactions couple animation with perception, aim and movement. Being hit, suppressed or wounded must change **what the body can do** (move, see, aim, traverse) in a way that is visible to observers and consistent for AI and player. This document defines flinches, stumbles, knockdowns, the suppression posture layer, injury effects, grabs (victim side) and death/ragdoll hand-off.

## Responsibilities / Non-goals

**Responsibilities**
- Reaction selection from damage/impulse events (flinch, stagger, knockdown).
- Suppression posture layer driven by suppression value and morale state.
- Injury effects on locomotion, aim, reload, traversal requirements.
- Victim side of grabs (synced animation, input restrictions).
- Death → ragdoll → corpse record hand-off.
- Exposing reaction state in the body snapshot (`Stumbling`, `Grabbed`, `CanFire`).

**Non-goals**
- Damage calculation and health model (game systems).
- Morale/stress values (psychology layer) — read as inputs.
- Attacker side of grabs (creature melee docs).

## Concepts

| Event | Animation | Coupled effects |
|---|---|---|
| Light hit | Additive flinch | Aim jerk (aim model), stress ↑ |
| Heavy hit / explosion near | Stumble (root motion, limited warp) | `CanFire=false` briefly, movement interrupted |
| Stability exceeded | Knockdown + recovery | Long vulnerability, prone recovery |
| Suppressed | **Posture layer:** head down, shoulders hunched, lower stance | **Perception reduced** (head down sees less), aim floor ↑, prefers cover |
| Leg wound | Limp locomotion | Max speed ↓, no sprint, no vault/jump links |
| Arm wound | Shaky aim layer | Aim floor ↑, reload/swap slower |
| Grabbed | Synced grab anim (size-class rig + IK) | Input restricted, escape meter, limited weapon use |
| Death | Ragdoll (Box3D) | Corpse record, loot container, scent source |

**Stability:** a value from stance (prone most stable), weight/encumbrance, gear (heavy armour), and current motion. An impulse greater than stability causes a stagger; much greater causes a knockdown.

**Suppression value:** accumulates from near misses (bullet crack within radius), impacts close by and explosions; decays over seconds; scaled by experience/discipline.

## Data

Sketch:

```cpp
struct FReactionState {                 // ECS component
    uint8  Active;                      // None, Flinch, Stagger, Knockdown, Recovering, Grabbed
    float  T;                           // time in reaction
    float  StaggerAccum;                // recent impulse accumulation
    float  Suppression;                 // 0..1
    uint16 WoundFlags;                  // LegL, LegR, ArmL, ArmR, Torso, Head
    float  LimpFactor;                  // derived speed multiplier
};

struct FReactionTuning {                // data asset per archetype/species
    float FlinchImpulse, StaggerImpulse, KnockdownImpulse;
    float SuppressionDecayPerSec, PostureOnset;
    float LegWoundSpeedMul, ArmWoundAimMul, ArmWoundReloadMul;
    float KnockdownRecoverTime;
};
```

## Runtime

1. Damage/impulse event (ECS) → reaction system compares impulse against stability → selects reaction.
2. Reaction plays as additive (flinch) or full-body root motion (stagger/knockdown) with limited warping (stay on navmesh, avoid walls).
3. Snapshot flags updated: `Stumbling`, `KnockedDown`, `CanFire=false` while active.
4. Suppression posture: when `Suppression ≥ PostureOnset` (or morale state Pinned), posture layer blends in. Perception reads **head pose** from the snapshot, so the vision cone and gain drop automatically; no special-case code in perception.
5. Injuries modify locomotion limits (speed, sprint permission), aim modifiers and capability flags used by nav-link requirements.
6. Grabbed: synced animation controlled by the grab state machine; victim input restricted; escape meter progresses; teammate damage to attacker always staggers attacker (release).
7. Death: ragdoll (pooled, capped concurrent count), then corpse record for A-Life, loot and scavengers.

**Observers:** other agents perceive limping, posture, knockdowns through animation (vision), never internal values. Beliefs may mark a track `Wounded` from a seen limp or heard pain sound.

## Interfaces

| Direction | Interface |
|---|---|
| In | Damage/impulse events, suppression stimuli, morale state (Pinned), grab state machine |
| Out | Snapshot flags and pose; locomotion limits; aim modifiers; capability flags for nav links |
| Out | Sound events (pain, impact) into stimulus system |

## Parameters

| Parameter | Default | Range |
|---|---|---|
| Suppression decay | 0.25 /s | 0.1–0.5 |
| Posture onset | 0.5 | 0.3–0.7 |
| Leg wound speed multiplier | 0.6 | 0.4–0.8 |
| Arm wound aim floor multiplier | 1.6 | 1.2–2.5 |
| Knockdown recover time | 1.5 s | 1.0–3.0 |
| Concurrent ragdolls cap | 16 | 8–32 |

## Budgets

- Reaction selection ≤ 1 µs per event.
- Animation/ragdoll costs are game-side; ragdoll cap and pooling enforce limits.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Stagger warp would leave navmesh | Clamp displacement; use in-place stagger |
| Ragdoll cap reached | Oldest ragdoll freezes into static pose |
| Grab sync fails (geometry) | Release both actors, short stagger |

## Debugging

- Overlay: stability vs impulse per hit, suppression bar, posture blend weight, wound flags.
- Perception debug shows reduced FOV when posture active.

## Tests & KPIs

- Suppressed agents have reduced vision FOV/gain (perception test using posture pose).
- Leg-wounded agents never path through vault/jump links (property).
- Teammate damage to a grabbing attacker always releases the victim (scenario).
- KPIs: knockdowns per fight, time spent suppressed, ragdoll cap hits.

## Modding

Reaction tuning per archetype/species is data; new reaction animations via anim sets; grab rigs by size class.

## Open questions

- Partial dismemberment effects on locomotion for creatures (three-legged dog) — data-only or special locomotion sets?

## See also

- [intents-and-body-channels.md](intents-and-body-channels.md)
- [footsteps-and-body-noise.md](footsteps-and-body-noise.md)
- [traversal-and-doors.md](traversal-and-doors.md)
