---
title: Architecture Overview
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on: [vision-and-goals.md, principles.md]
related-adrs: [ADR-0001, ADR-0002, ADR-0003, ADR-0004, ADR-0009]
---

# Architecture Overview

This page is the map. Every box links to the folder that explains it. For the detailed engineering description read
[technical-description.md](technical-description.md).

## 1. The big picture

```
┌──────────────────────────────────── AI THREAD (fixed 60 Hz) ─────────────────────────────────────────┐
│                                                                                                       │
│  STRATEGIC     Faction layer · A-Life (discrete events, world graph)        0.1–1 Hz  → 09-alife-lod   │
│  PLATOON       Platoon HTN (multi-squad ops)                                 ~1 Hz     → 05, 04/htn     │
│  SQUAD         Squad HTN · job board · attack tokens · squad sensors         1–2 Hz    → 04/htn, 05     │
│  INDIVIDUAL    Dual utility (what do I want now?)                            5–10 Hz   → 04/utility     │
│  EXECUTION     HFSM (StateTree-authored, custom runtime) → verbs             60 Hz     → 04/hfsm        │
│  SENSING       Perception (hearing, vision, smell, special) → beliefs        30 Hz     → 02, 03         │
│  SPATIAL       TQS · terrain analysis · influence maps · viewsheds           on demand → 06             │
│  PSYCHE        Morale · drives (creatures) · needs (daily life)              event/low → 10, 11, 13     │
│                                                                                                       │
└──────────┬─────────────────────────────────────────────────────────────────────────▲──────────────────┘
           │ commands (intent IDs)                                                    │ snapshot (by LOD tier)
           │                                                                          │ ticket results
┌──────────▼─────────────────────────────── PORTS ───────────────────────────────────┴──────────────────┐
│ IPhysicsQuery · INavQuery · IWorldQuery · ITacticalQuery · IMovementSink · IInventoryPort · IWeaponPort│
│ ISoundEvents · IHazardQuery          → 01-core-runtime/ports-and-contracts.md                         │
└──────────┬───────────────────────────────────────────────────────────────────────────────────────────┘
           │ default implementation: UE world / UE navmesh / actors      (prototype, editor previews)
           │ game implementation:    Box3D / Recast / Flecs systems      (shipping)
┌──────────▼───────────────────────────── GAME (Flecs threads) ────────────────────────────────────────┐
│ Body components · movement & avoidance · weapons & ballistics · inventory · animation · hazards ·     │
│ stimulus event system · replication                                                                   │
└──────────────────────────────────────────────────────────────────────────────────────────────────────┘
```

## 2. Data flow in one tick

```
Flecs frame N:  apply AI commands → movement/weapons/inventory → Box3D step → batched AI queries (tickets)
                → stimulus events → build snapshot (per LOD tier, sorted by entity ID) → publish (atomic swap)

AI tick k:      acquire snapshot → build spatial index → drain stimuli → perception (30 Hz slice)
                → beliefs (tracks, particles, hazard tracks) → derived facts → squad sensors / HTN (slices)
                → utility (slices + interrupts) → HFSM tick (verbs; TQS/nav/ray tickets) → aim
                → far tier slice → A-Life events (budget) → emit commands → publish
```

Sync points: snapshot publish, command drain, ticket completion. Nothing else is shared.
→ [Threading and frame timeline](../01-core-runtime/threading-and-frame-timeline.md),
[AI–ECS contract](../01-core-runtime/ecs-contract.md)

## 3. The decision stack

| Layer | Technique | Answers | Docs |
|---|---|---|---|
| Faction / A-Life | Goals + discrete events + GOAP-style needs | What does the faction/squad want over hours? | [09-alife-lod](../09-alife-lod/) |
| Platoon | HTN | How do several squads coordinate? | [platoon domain](../04-decision/htn/domains/platoon.md) |
| Squad | **HTN** + job board | Which tactic, who does what? | [squad-htn](../04-decision/htn/squad-htn.md), [job board](../05-squads-factions/job-board-and-claims.md) |
| Individual | **Dual utility** | What do I do now (incl. my job vs my survival)? | [utility-ai](../04-decision/utility/utility-ai.md) |
| Execution | **HFSM + verbs** | How exactly, step by step? | [hfsm-runtime](../04-decision/hfsm/hfsm-runtime.md) |

## 4. Knowledge flow

```
Ground truth ──► PERCEPTION (only reader of truth) ──► BELIEFS ──► FACTS ──► decisions / TQS / aim / learning
                  delays · errors · attention          tracks       blackboard
                                                       particles    squad world state
                  callouts (sound events) ───────────► squad picture ──► faction intel ──► A-Life
```
→ [02-perception](../02-perception/), [03-memory-beliefs](../03-memory-beliefs/)

## 5. Simulation tiers

| Tier | Count | Brain | Body |
|---|---|---|---|
| Near | ~100 | Full stack | Full ECS + animation |
| Far | ~500 | Squad HTN + utility at low rate, far HFSM program | Light ECS, sampled shots |
| Very far | thousands | A-Life records, populations, statistical combat | No entity |

→ [LOD tiers](../09-alife-lod/lod-tiers-and-relevance.md), [Tier transitions](../09-alife-lod/tier-transitions.md)

## 6. Domain systems on top of the core

| Domain | Folder |
|---|---|
| Combat: engagement, aim, trigger, ballistics, hands, fairness, open-terrain tactics | [07-combat](../07-combat/) |
| Movement & animation coupling | [08-movement-animation](../08-movement-animation/) |
| Psychology: morale, breakdowns, surrender, commands | [10-psychology](../10-psychology/) |
| Creatures: drives, packs, melee/grabs, psi, hazards, ecology, swarms | [11-creatures](../11-creatures/) |
| Environment: hazard framework, grenades, fire, anomalies, emissions, weather | [12-environment](../12-environment/) |
| Daily life: activities, rosters, scenes, needs, agendas | [13-daily-life](../13-daily-life/) |

## 7. Authoring → cook → runtime

```
UE editor assets (StateTree with AI schema, Utility profiles, HTN domains, TQS queries, Blackboard layouts,
Perception/Species/Hazard/Activity defs, Doctrines, Fixtures)
        │ cooker: validation, LUTs, bytecode, resolved offsets, hashes
        ▼
Flat binary programs (no UObjects) ──► AI runtime (AI thread)
        ▲
Mods: layered data + sandboxed scripts (validated by the same cooker)
```
→ [Cooker and binary formats](../14-tools/cooker-and-binary-formats.md), [14-tools/editors](../14-tools/editors/)

## 8. Quality loop

```
Fixtures & scenarios ─► headless sim (mock or real ports) ─► invariants · KPIs · sensitivity · perf gates ─► CI
         ▲                                                                                                │
         └──────────── trace / replay / counterfactual replay of playtests ◄──────────────────────────────┘
```
→ [15-testing-quality](../15-testing-quality/), [14-tools/debugging](../14-tools/debugging/)

## 9. Where to go next

- Engineering depth: [technical-description.md](technical-description.md), [C++ examples](../19-cpp-examples/cpp-examples.md)
- Concrete behaviour: [ClearBuilding walkthrough](../18-walkthroughs/clear-building.md)
- Why we chose this: [decisions/](decisions/)
