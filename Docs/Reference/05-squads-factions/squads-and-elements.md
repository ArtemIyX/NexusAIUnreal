---
title: Squads and elements
status: draft
owner: AI team
last-updated: 2026-11-25
depends-on:
  - ../04-decision/htn/squad-htn.md
  - ../05-squads-factions/job-board-and-claims.md
  - ../03-memory-beliefs/squad-knowledge-and-comms.md
related-adrs:
  - ../00-overview/decisions/adr-0003-htn-for-squads.md
---

# Squads and elements

## Purpose

A **squad** is the basic unit of coordinated behaviour. 2–8 agents (humans) or a pack/herd
(creatures) share one squad record, one squad picture (fused beliefs), one job board and one
squad HTN planner. **Elements** (fire teams) are dynamic subgroups inside a squad used by tactics
(base of fire / manoeuvre / support / security, entry / support / security in CQB).

The squad layer decides **what the group does**; individuals decide **how to survive while
doing it** (utility), and HFSM executes. Squads never puppet members.

## Responsibilities / Non-goals

| Responsibilities | Non-goals |
|---|---|
| Own squad record (members, leader, elements, intent, morale, cohesion) | Moving bodies (HFSM / movement do that) |
| Maintain the squad world state for the HTN planner | Individual survival decisions (utility) |
| Split/merge elements and assign roles | Faction-level strategy (platoon / A-Life layers) |
| Host the squad job board and reservations scope | Dialogue or social interaction content |
| Track compliance, casualties, regrouping | Perception (members perceive; squad only fuses) |

## Concepts

| Term | Meaning |
|---|---|
| Squad record | Persistent A-Life record; exists in every LOD tier |
| Squad picture | Fused tracks from members' callouts/radio (see squad knowledge doc) |
| Squad world state | Compact facts (`FSquadWorldState`) the HTN plans over |
| Element | Subgroup with an element id (A, B, Support, Security, Entry) |
| Role | Per-member label written to blackboard (`Role`, `Element`, `Sector`) |
| Leader | Member with leadership; orders travel through him via callouts |
| Cohesion | How together the squad is (distance, comms, morale spread) |
| Pack | Creature squad variant using pack domains (alpha, flankers, harassers) |

### Squad sizes and default structure

| Size | Default elements |
|---|---|
| 2–3 | Buddy team(s): one moves, one covers |
| 4–8 | Leader + two fire teams (A = base of fire w/ MG/DMR if present, B = manoeuvre) |
| + DMR/sniper | Support element (overwatch, counter-snipe, spotter) |
| Pack | Alpha + flankers + harassers + followers |

Roles are reassigned after casualties (dead MG gunner → `PickUpWeapon` job for a rifleman).

## Data

```cpp
// Sketch
struct FSquadRecord {
    uint32 Id; uint32 Seed; uint16 Faction; uint16 Doctrine;
    TArray<uint32, TFixedAllocator<8>> Members;
    uint32 Leader;
    uint8  ElementOf[8];          // index → element id
    FSquadIntent Intent;          // goal, plan step, target POI/slot, route (A-Life bridge)
    float  Morale, Cohesion;
    FSquadKnowledge Knowledge;    // compressed squad picture for far/very far
};

struct FSquadWorldState {         // cooked schema, see squad-htn.md
    uint64 Flags;                 // EnemyKnown, EnemyInBuilding, UnderFire, MemberDown, LeaderAlive...
    float  Values[32];            // Outnumber, AvgHealth, AvgAmmo, Morale, ThreatDistance, FireSuperiority...
    uint8  Elements[8];
};
```

Per-member blackboard keys written by the squad: `Role`, `Element`, `AssignedJob`, `Sector`,
`RallyPoint`, `FormationSlot`, `SquadContactState`.

## Runtime

```
Squad tick (1–2 Hz + triggers, AI thread, single writer per squad):
  1. Fold member reports  → squad picture, compliance, casualties
  2. Run sensors          → FSquadWorldState (beliefs only)
  3. Replan if triggered  → HTN plan + method trace
  4. Advance plan phase   → operators post jobs / set roles / sectors
  5. Allocate jobs        → claims (job-board-and-claims.md)
  6. Write blackboard     → Role, Element, Sector, AssignedJob
```

### Element management

| Operator | Effect |
|---|---|
| `SplitElements(rule)` | Partition members by weapon, health, morale, distance (e.g. `Entry={Point,Lead}`) |
| `MergeElements` | Back to one element (consolidate) |
| `AssignRole(element, role)` | Writes `Role` for all members of the element |
| `SetSector(element, sector)` | Area to watch/fire into |
| `SetFormation(type)` | Column, file, wedge, line; spacing from doctrine |
| `SetRallyPoint(point)` | Chosen during movement, behind dead ground |

### Formations

Members follow their own path corridors towards formation slots relative to the leader's path
(column on roads, wedge in open, file in forest/tunnels). In contact, formations dissolve into
cover-to-cover movement driven by jobs.

### Replan triggers

New threat, casualty, leader killed, step failed, invariant broken, big world-state delta,
periodic ~3 s check. Commitment via method-trace priority (see squad-htn.md).

### Leader loss

Leader death → **confusion window 2–5 s** (no new orders, morale hit) → new leader elected by
rank/experience/morale → replan. Doctrine controls succession speed (military fast, bandits slow
or scatter).

## Interfaces

| Direction | Data |
|---|---|
| In | Member reports (job progress/failure, `CantReach`, `Suppressed`), callouts, radio, morale |
| In | Faction/platoon jobs (`HoldArea`, `Reinforce`) |
| Out | Blackboard keys per member, job board entries, reservations, callouts |
| Out | Squad record updates for A-Life (intent, morale, casualties) |

## Parameters

| Parameter | Default | Range | Unit |
|---|---|---|---|
| Squad tick rate | 1.5 | 0.5–4 | Hz |
| Leader confusion window | 3 | 1–8 | s |
| Min cohesion distance (warn) | 40 | 15–100 | m |
| Formation spacing (open) | 8 | 3–20 | m |
| Formation spacing (forest) | 4 | 2–10 | m |
| Max members | 8 | 2–8 | count |

## Budgets

Squad sensors + HTN for ~20 near squads: ≤ 0.3 ms avg / 0.8 ms peak on the AI thread
(see `20-roadmap` performance budgets). Squad memory ≤ 4 KB per squad.

## Failure modes & fallbacks

| Failure | Fallback |
|---|---|
| No valid HTN method | Fallback method `HoldAndFight` / `Regroup` (cook-time guaranteed) |
| Members scattered (cohesion low) | Sub-squad split: stragglers act as independent element, rally later |
| All members refuse jobs (low compliance) | `LowCompliance` fact → safer methods, `BreakContact` |
| Leader and comms lost | Members fall back to individual utility, squad record persists |

## Debugging

Squad inspector: members, elements, roles, plan with current step, method trace, rejected methods
(explain mode), jobs and claims, compliance, cohesion. Overlay: element colours, sectors, rally
point, formation slots.

## Tests & KPIs

- Role reassignment after MG gunner death within N s (scenario).
- No squad left without a leader for longer than the confusion window + 1 s.
- Cohesion KPI: average member spread by terrain type.
- Plan thrash < N replans/min (anomaly detector).

## Modding

Mods define squad compositions per faction, element split rules, formation types and doctrine
weights as data. New operators need C++ (registry hash checked).

## Open questions

- Should squads merge on the fly when two allied squads meet after heavy losses?
- Maximum pack size for creatures (data vs hard cap)?

## See also

- [Squad HTN](../04-decision/htn/squad-htn.md)
- [Job board and claims](job-board-and-claims.md)
- [Platoon coordination](platoon-coordination.md)
- [Communication and leadership](communication-and-leadership.md)
