---
title: AI Modding Overview
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - 17-modding/data-layering-and-injection.md
  - 17-modding/scripting-sandbox.md
  - 17-modding/validation-and-versioning.md
related-adrs: []
---

# AI Modding Overview

## Purpose

Explain what modders can change in the AI layer, how, and what protects the game (performance, fairness, stability) from broken or hostile mods. Mods are a first-class target: a modder must be able to add "a tamed bear with a balalaika" or "1000 rats hunting you" without engine code.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Define moddable surface | Native code plugins (not supported) |
| Data layering, method injection, overrides | Changing engine caps or fairness rules |
| Sandboxed scripts at low rate | Scripts in hot loops |
| Validation, versioning, readable errors | |

## Concepts

### Principle: data + sandboxed script

| Layer | Who | What |
|---|---|---|
| **Data (primary)** | All modders | Compose existing verbs, considerations, TQS tests, HTN methods, activities, hazards, species, attacks, factions as cooked assets |
| **Sandboxed script (secondary)** | Advanced modders | Narrow hooks: custom considerations/preconditions (low rate, cached), ability effects, A-Life goal scoring, world-event handlers |
| **Native code** | Game team only | New verbs, TQS tests, sensors, operators (shipped in game updates) |

### Moddable surface

| Area | Moddable via data | Script hooks |
|---|---|---|
| Factions, relations, doctrine | Yes | Goal scoring |
| Utility profiles, considerations, personalities | Yes | Custom consideration |
| HFSM behaviours (StateTree subtrees with existing verbs) | Yes | — |
| Squad HTN domains, methods, doctrines | Yes (incl. **method injection**) | Custom precondition |
| TQS queries | Yes | — |
| Perception profiles, sound categories, materials | Yes | — |
| Species, attacks, grabs, psi abilities, legends traits | Yes | Ability effects |
| Swarms | Yes (counts clamped by caps) | — |
| Hazards (HazardDef) | Yes | On-enter / on-tick (low rate) |
| Activities, smart objects, rosters, cultures | Yes | Agenda logic |
| Companions / taming | Yes (any species with TameDef) | Ability effects |
| A-Life (POI templates, populations, world events, economy) | Yes | World-event handlers |
| Scenarios / arenas (testing) | Yes | — |

### What mods cannot change

- Engine caps and budgets ([../16-performance/caps-and-degradation.md](../16-performance/caps-and-degradation.md)).
- Fairness constraints (visibility-gated aim, truth-leak boundary, Warning step for neutrals unless attacked).
- Thread model, snapshot/command contract.

### Example: "tamed bear with balalaika and vodka"

```
SpeciesDef  Bear (base game)
TameDef     Mod.TameBear       trust rules: food = fish, honey; fear = fire
AbilityDef  Mod.PlayBalalaika  verbs: PlayGesture(BearBalalaika), Sound(BalalaikaLoop), Aura(MoraleBuff, r=10m), Cooldown 120s
AbilityDef  Mod.ShareVodka     verbs: UseItem(Vodka, target=ally), StatusEffect(Drunk)
Companion   uses pack system with player as alpha (no new code)
Validation  checks: locomotion, nav agent size (large), required anim set (follow/stay/attack/idle) present
```

## Data

Mod package layout:

```
MyMod/
  mod.json                 // id, version, game version range, dependencies, load order hints
  Content/AI/...           // assets (overrides, injections, new defs)
  Scripts/...              // sandboxed scripts (Lua or WASM — decided at implementation)
  Tests/...                // optional scenario/arena assets
```

## Runtime

1. Load order resolved (dependencies, hints).
2. Layered merge ([data-layering-and-injection.md](data-layering-and-injection.md)).
3. Cook/validate ([validation-and-versioning.md](validation-and-versioning.md)).
4. Load cooked binaries; scripts compiled/loaded into sandbox ([scripting-sandbox.md](scripting-sandbox.md)).

## Interfaces

- Modkit: editor with AI asset editors, cooker, validator, headless scenario runner, perf check.
- Generated reference docs (verbs, facts, TQS tests, operators, stimulus categories) are the modding API docs.

## Parameters

See linked documents.

## Budgets

Script budget 0.3 ms/frame min-spec; mod content subject to all caps.

## Failure modes & fallbacks

Invalid mod content is rejected with readable errors; the game loads without the broken asset (or refuses the mod, per severity).

## Debugging

All debug tools (overlay, inspectors, trace) show mod asset names via debug tables.

## Tests & KPIs

Mod validation pass rate; script budget violations; crash-free mod loading (fuzzed).

## Modding

This folder.

## Open questions

- Lua vs WASM; Workshop distribution format.

## See also

- [data-layering-and-injection.md](data-layering-and-injection.md), [scripting-sandbox.md](scripting-sandbox.md), [validation-and-versioning.md](validation-and-versioning.md)
