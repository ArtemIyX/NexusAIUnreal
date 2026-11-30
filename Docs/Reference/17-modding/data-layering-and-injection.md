---
title: Data Layering, Overrides and Injection
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 17-modding/modding-overview.md
related-adrs: []
---

# Data Layering, Overrides and Injection

## Purpose

Define how base game data and multiple mods combine into one cooked AI dataset deterministically, so that mods stay compatible with each other and with game updates.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Asset identity, layers, merge semantics | Asset file formats in UE |
| Overrides, patches, injections | |
| Conflict detection and reporting | |

## Concepts

### Asset identity

Every AI asset and every **sub-element** that mods may target has a stable id:

```
Faction:Bandit
Utility:Combat.Human/Option:Reload/Consideration:MagFraction
Htn:Military/Compound:Combat/Method:FlankAssault
Tqs:FindCover/Test:CoversFrom
Activity:Bandit.GuitarAtFire
Species:Wolf/Attack:Lunge
```

Ids are strings hashed at cook; debug tables keep names.

### Layers

```
Layer 0  Base game
Layer 1  Official DLC / updates
Layer 2+ Mods in resolved load order
```

Later layers win, following merge semantics per operation.

### Operations

| Operation | Meaning | Example |
|---|---|---|
| **Add** | New asset/element with new id | New faction, new activity |
| **Override** | Replace whole asset/element by id | Replace `Tqs:FindCover` |
| **Patch** | Change specific fields | `Utility:...Reload.Weight = 0.9` |
| **Inject** | Insert element into a list with explicit position/priority | Add method to `Compound:Combat` at priority 55 |
| **Remove** | Disable element by id | Remove `Activity:Bandit.CardGame` |

### HTN method injection

```yaml
# Sketch
inject:
  target: Htn:Military/Compound:CrossOpenGround
  method:
    id: Mod.SmokeScreen
    priority: 60
    precondition: "HaveSmoke && ExposureToObjective > 0.6"
    subtasks:
      - PostJob(ThrowSmoke, BetweenThreatAndRoute, maxClaimants=1)
      - WaitUntil(SmokeActive, 4s)
      - MoveElement(All, FindPointAcrossOpen, Assault)
```

Injected methods are ordered by priority among the compound's methods; ties broken by layer then id (deterministic).

### Utility injection

Options can be injected into buckets; considerations into options (with compensation automatically recomputed).

### Merge semantics per data type

| Type | Semantics |
|---|---|
| Scalar fields | Last layer wins (patch) |
| Curves | Replace whole curve |
| Lists with ids (methods, options, considerations, slots) | Merge by id; inject by priority; remove by id |
| Lists without ids | Replace whole list (warning) |
| References | Must resolve after merge (validator) |

## Data

```cpp
// Sketch
struct FAIDataLayer {
    FName  LayerId;          // "Base", "DLC1", "Mod.TameBear"
    int32  Order;
    TArray<FAIDataOp> Ops;   // Add/Override/Patch/Inject/Remove with target ids
};
```

## Runtime

1. Resolve load order (dependencies first, then hints, then alphabetical id for ties).
2. Apply layers in order to an in-memory asset graph.
3. Record provenance per element (which layer last touched it).
4. Validate and cook merged graph.

## Interfaces

- Modkit "Merged view": shows final asset with provenance per field.
- Conflict report: two mods overriding the same element → warning with both mod ids; last wins.

## Parameters

| Parameter | Default |
|---|---|
| Conflict severity (override same element) | Warning |
| Remove of base element required by others | Error |

## Budgets

Merge+validate of full game data < 30 s at game start (cached by content hash).

## Failure modes & fallbacks

| Situation | Behaviour |
|---|---|
| Dangling reference after merge | Error; offending mod asset disabled |
| Injection target missing (game update renamed) | Error with migration hint |
| Patch to out-of-range value | Clamped + warning, or error per schema |

## Debugging

Provenance in debug views ("Method `Mod.SmokeScreen` from mod TacticsPlus chose …").

## Tests & KPIs

Fuzzed random op sequences never produce corrupt state; merge determinism (same mods → same hash).

## Modding

This document.

## Open questions

- Whether to allow conditional patches (only if another mod present).

## See also

- [validation-and-versioning.md](validation-and-versioning.md)
