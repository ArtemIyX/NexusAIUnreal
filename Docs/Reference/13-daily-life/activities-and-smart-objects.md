---
title: Activities and smart objects
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [daily-life-overview.md, ../04-decision/hfsm/verbs.md, ../09-alife-lod/world-graph.md]
related-adrs: [adr-0002-statetree-editor-custom-runtime]
---

# Activities and smart objects

## Purpose

Defines the **activity** asset (what an agent does), the **smart object** (what the world advertises) and
**slots** (where), plus the HFSM subtree skeleton every activity follows.

## Responsibilities / Non-goals

**Responsibilities**: activity definitions, smart object definitions, slot reservation, prop handling,
activity execution skeleton, world/perception/social/economy effects.

**Non-goals**: who gets assigned (`duty-rosters.md`, `needs-and-agendas.md`), multi-actor sync (`scenes.md`).

## Concepts

- **Activity**: guitar, smoke, sleep, guard post, patrol, cook, clean weapon, radio watch, card game, hunt…
- **Smart object**: campfire (sit ×6, cook ×1, music ×1), bench, bed, workbench, radio, stash, gate, barrel table.
- **Slot**: reservable transform + pose + clearance for one role.
- **Props**: real inventory items (guitar) or smart-object props (cards, pot). **Hands channel applies**:
  holding a guitar = weapon not ready.

## Data

```cpp
// Sketch
struct FActivityDef {
    FName Id; EActivityCategory Category;          // Social, Duty, Expedition, Covert, Need
    FTagQuery Requirements;                        // culture, role, traits (musician, smoker), items
    FTimeWindows Windows;                          // preferred hours; weather (indoors when raining)
    float MaxArousal;                              // can't start while alert
    TArray<FActivityRole> Roles;                   // name, min/max, slot type, HFSM subtree, props
    FFloatRange Duration;
    TArray<FNeedEffect>   NeedEffects;             // fun+, social+, stress−, fatigue−, hunger−
    TArray<FWorldEffect>  WorldEffects;            // fire lit, food cooked, gear repaired, gate closed
    TArray<FSocialEffect> SocialEffects;           // cohesion+, relation ±
    TArray<FSignature>    Signatures;              // music, talking, laughter, light, cooking smell
    FPerceptionState      ActorPerception;         // sleeping eyes closed, card game narrowed attention
    FInterruptProfile     Interrupts;              // see interrupts-and-resume.md
    TArray<FConsideration> Utility;                // personality fit, needs, friends, novelty
};

struct FSmartObjectDef {
    TArray<FAdvertisedActivity> Activities;        // activity + slots/roles
    TArray<FSlotDef> Slots;                        // local transforms, poses, clearance
    FSmartObjectState DefaultState;                // lit/out, open/closed, stocked/empty
    TArray<FPropDef> Props;
};
```

## Runtime

### Execution skeleton (HFSM subtree template)

```
Approach   → MoveToSlot(slot, arrivePose)               // reservation already held
Setup      → AttachProp(guitar), UseSmartObject(light fire)
Loop       → PlayLoop(anim set) + idle variants, micro-behaviours, chatter barks,
             head-look to nearby people/sounds (perception-driven)
Teardown   → DetachProp, UseSmartObject(state change)
Exit       → release slot, apply need/world/social effects   (Exit ALWAYS runs)
```

Verbs: `MoveToSlot`, `AttachProp`, `DetachProp`, `PlayLoop`, `PlayGesture`, `Chat`, `UseSmartObject`,
`LookAround`, `WaitSceneEvent`.

### Slots in a procedural world

- POI templates define slot layouts and smart object placements; generator picks prop variants.
- Stream-in refinement snaps/validates slots (reachable, clearance, sittable).
- **Occupying faction's culture** loads its activity set: same farmhouse → bandits: barrel tables, drinking,
  cards; military: sentry post, radio watch, weapon cleaning.

### Effects

| Kind | Examples |
|---|---|
| World | Campfire lit/out, food stock, gear repaired, stash refilled, gate closed, traps set |
| Perception | Music raises local noise floor (masks footsteps) and reveals camp; campfire light visible far, light adaptation; smoking ember; cooking smell attracts mutants |
| Social | Shared meals/music raise cohesion; cards + alcohol + temper → argument |
| Economy | Repairs, cooking consume/produce items |

## Interfaces

| Direction | Interface |
|---|---|
| In | Assignment (duty / utility / scene), inventory (props), smart object state |
| Out | Slot reservations, ECS commands (anim, props), stimuli, effects |

## Parameters

| Name | Default | Range | Unit |
|---|---|---|---|
| Slot lease while interrupted | 120 | 10–600 | s |
| Prop drop time (guitar → weapon) | 1.5 | 0.5–3 | s |

## Budgets

- Activity loop ≤ 15 µs/tick per agent (mostly waiting on anim events).

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| Missing prop item | Activity requirement fails → not offered |
| Slot reservation lost | Exit + reselect |
| Animation missing (mod) | Cook validation error; runtime fallback idle loop |

## Debugging

- Smart object gizmos, slot occupancy, activity state per agent, effect log.

## Tests & KPIs

- No slot double occupancy (property); Exit always releases props/slots; effects applied once per activity.
- KPI: activity variety entropy per agent per day.

## Modding

Activities, smart objects, props, slot layouts are data; custom loop logic via HFSM subtrees (cooked).

## Open questions

- Shared prop ownership (camp guitar vs personal guitar) rules.

## See also

- `scenes.md`, `interrupts-and-resume.md`, `schedules-and-culture.md`, `08-movement-animation/intents-and-body-channels.md`
