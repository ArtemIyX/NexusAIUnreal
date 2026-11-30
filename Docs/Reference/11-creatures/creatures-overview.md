---
title: Non-human AI overview
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [../01-core-runtime/ports-and-contracts.md, ../02-perception/perception-overview.md, ../03-memory-beliefs/memory-overview.md, ../04-decision/utility/utility-ai.md, ../04-decision/hfsm/hfsm-runtime.md, ../04-decision/htn/squad-htn.md, ../06-spatial-reasoning/tqs/tqs-overview.md, ../09-alife-lod/lod-tiers-and-relevance.md]
related-adrs: [adr-0004-dual-utility-selection]
---

# Non-human AI overview

## Purpose

Entry point for creature AI: animals (bear, wolf, dog), STALKER-like mutants, anomalous creatures, swarms and exotic **smart hazards** (living tree, nature turret, wandering black hole). Explains the taxonomy, what is reused from human AI, and what is new.

## Responsibilities / Non-goals

**Responsibilities**: taxonomy, reuse map, requirement summary, index of creature docs.
**Non-goals**: details of each subsystem (linked docs).

## Concepts

### Requirements (user decisions)

| Topic | Decision |
|---|---|
| Range | Animals, mutants, anomalous, exotic entities |
| Roles | Pack hunters, ambush predators, territorial heavies, swarms/psi |
| Ecology | Full: food chain, humans vs mutants, species relations, A-Life |
| Scale | Medium: 15–40 near, 1–3 thousand in world (mods may push swarms to 1000 rats) |
| Exotics | Smart hazards, not full brains |
| Melee | Physical with grabs; harsh but telegraphed |
| Psi | Perception tricks, NPC control, player body effects, full player control (can kill teammates) |
| Readability | Readable and learnable tells |
| Smell | Full wind field + scent trails |
| Lifecycle | Lairs/territories, day/night, migration/events, mutant economy |
| Memory | Individual + species |
| Player relations | Taming any species (data), lure/bait, intimidation |
| Locomotion | Quadrupeds + jumps, climbers, fliers, burrowers/phasing |
| Uniques | Alphas + procedural legends (seeded + emergent) |
| Interiors | Species-dependent |
| Mods | Data + sandboxed scripts |
| Multiplayer | Gameplay exact, visuals approximate |

### Taxonomy

| Class | Examples | Brain | Cost |
|---|---|---|---|
| Creature agents | Dogs, wolves, boars, bears, mutants, anomalous, alphas, legends | Full framework | ≤ human |
| Swarms | Rats, insects | One brain per swarm; ECS boids | Very cheap per member |
| Smart hazards | Living tree, nature turret, black hole, anomaly fields | Sensors + rule HFSM | Cheapest |

### Reuse map

| Reused as-is | Reused with different data | New |
|---|---|---|
| Ports, snapshot, tickets, threading | Perception profiles | Smell & wind |
| Beliefs, particle filter | Utility (drive-based) | Drives & courage |
| HFSM runtime, verbs | HTN (pack domains) | Melee & grabs |
| TQS | Movement intents (quadruped) | Psi & phantom stimuli |
| Job board, reservations, attack tokens | Memory (species-regional) | Climb/fly/burrow nav |
| Trace, debug, tests, LOD | A-Life (populations, lairs, diet) | Hazard brains, population records |

## Data

Key assets: `SpeciesDef`, `EcologyDef`, `AttackDef`, `GrabDef`, `PsiAbilityDef`, `HazardDef` (shared with environment), `LegendDef`, `TameDef`, `SwarmDef`.

```cpp
// Sketch
struct FSpeciesDef {
    FName Id; ESizeClass Size; TArray<ELocomotion> Locomotion; FName NavAgent;
    FSensesProfile Senses;            // hearing, vision, smell, special (psi/tremor/thermal)
    FDriveProfile Drives;             // baselines, rates, personality ranges
    FUtilityProfileRef Utility;       // drive-based buckets
    FHtnDomainRef PackDomain;         // optional
    TArray<FAttackDefRef> Attacks;
    TArray<FTell> Tells;              // readability catalogue
    FIntimidationSensitivity Fear;
};
```

## Runtime

Creatures run in the same AI thread pipeline: perception (+smell) → beliefs → drives/courage → utility → HFSM verbs → commands. Packs use squad records with pack HTN domains. Hazards run hazard brains. Swarms run one brain + ECS boids. Very far: population records.

## Interfaces

Same ports and facts as human AI, plus creature facts: `Hunger`, `Fear`, `Courage`, `Cornered`, `ScentStrength`, `ScentDir`, `PreyNearby`, `TerritoryIntrusion`.

## Parameters

See per-doc tables. Global: near creature cap (part of ~100 near agents), swarm boid cap 1500 (min spec).

## Budgets

Near creature ≤ 35 µs avg / 90 µs peak; swarm brain ≤ 30 µs; hazard brain ≤ 5 µs.

## Failure modes & fallbacks

Missing species data → cook error; missing locomotion support → species restricted to compatible nav.

## Debugging

Creature inspector: drives, courage vs threat, pack role, scent samples, attack state, grab state.

## Tests & KPIs

See each doc; global KPIs: lunges/min, grab lethality, smell detection times, population stability.

## Modding

New species entirely in data (+ sandboxed scripts for exotic abilities).

## Open questions

- Creature barks/vocal library scope.

## See also

[drives-and-courage.md](drives-and-courage.md) · [pack-behaviour.md](pack-behaviour.md) · [archetypes.md](archetypes.md) · [melee-and-grabs.md](melee-and-grabs.md) · [psi-and-phantoms.md](psi-and-phantoms.md) · [smart-hazards.md](smart-hazards.md) · [creature-locomotion.md](creature-locomotion.md) · [ecology-and-populations.md](ecology-and-populations.md) · [legends.md](legends.md) · [taming-bait-intimidation.md](taming-bait-intimidation.md) · [swarms.md](swarms.md)
